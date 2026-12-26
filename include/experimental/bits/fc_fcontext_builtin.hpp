
//          Copyright Oliver Kowalke 2026.
// Distributed under the Boost Software License, Version 1.0.
//    (See accompanying file LICENSE_1_0.txt or copy at
//          http://www.boost.org/LICENSE_1_0.txt)

#ifndef BOOST_CONTEXT_DETAIL_FCONTEXT_BUILTIN_H
#define BOOST_CONTEXT_DETAIL_FCONTEXT_BUILTIN_H

// jump_fcontext(), ontop_fcontext() and make_fcontext() with the built-in functions of the
// compiler (x86_64 and i386, SysV, ELF):
//
//    void __builtin_fiber_init( void * state, void * stack_top, void (* entry)( void *, void *) );
//    void * __builtin_fiber_switch( void * from, void * to, void * value);
//
// The compiler knows what a switch does: it saves only values that are needed later, without
// a list of clobbered registers that has to follow the extensions of the instruction set, and
// the switch obeys options such as -mretpoline. A state consists of six words. Its layout and
// the registers of the switch are the same for all compilers with these functions.
//
// Unlike the asm statement, make_fcontext() is not in the library. The library always
// contains the one for the asm statement, so that it does not matter which compiler has
// built it.

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <new>

#include <experimental/bits/fc_config.hpp>

// needs transfer_t, which fcontext.hpp defines before it includes this header
#if ! defined(BOOST_CONTEXT_DETAIL_FCONTEXT_H)
# error "include <experimental/bits/fc_fcontext.hpp> instead"
#endif

// the compiler starts a context like a function with two arguments in registers
#if defined(__i386__)
# define BOOST_CONTEXT_BUILTIN_ENTRY __attribute__((__fastcall__))
#else
# define BOOST_CONTEXT_BUILTIN_ENTRY
#endif

// AVX code must not mix with the legacy encoding of SSE instructions
#if defined(__AVX__)
# define BOOST_CONTEXT_BUILTIN_VEX "v"
#else
# define BOOST_CONTEXT_BUILTIN_VEX
#endif

namespace std {
namespace experimental {
namespace detail {

// throws std::system_error if the CET shadow stack is enabled
BOOST_CONTEXT_DECL void reject_cet_shadow_stack();

// make_fcontext() must not replace the function of the library
inline namespace fiber_builtins {

// A suspended context: what the built-in functions need to resume it, and what it passes to
// the context that it resumes. A fcontext_t is the address of this object, which is on the
// stack of the suspended context.
struct context_data {
    // first member: the built-in functions get the address of the context-data
    void *          state[ 6];
    void *          vp;
    transfer_t (*   fn)( transfer_t);
    // The built-in functions leave the FP control words alone, but every context has its own.
    std::uint32_t   mxcsr;
    std::uint16_t   x87_cw;

    [[gnu::always_inline]] void save_fpu() noexcept {
        __asm__ __volatile__( BOOST_CONTEXT_BUILTIN_VEX "stmxcsr %0" : "=m"( mxcsr) );
        __asm__ __volatile__( "fnstcw %0" : "=m"( x87_cw) );
    }

    // Of MXCSR only the control bits 6-15 count: the exception flags 0-5 are sticky and
    // caller-saved, so contexts often differ in them alone.
    [[gnu::always_inline]] bool same_fpu( context_data const& other) const noexcept {
        return 0 == ( ( mxcsr ^ other.mxcsr) & 0xffc0) && x87_cw == other.x87_cw;
    }
};

// Suspends `self` and resumes `to`, whose FP control words are different. This is a function
// that is not inlined, because the compiler does not know that floating-point operations
// depend on the control words: it could move one of the caller between the loads and the
// switch, where the control words are already those of `to`. After the switch they are those
// of `self`, because the context that resumes it has loaded them.
//
// It must not have a split-stack prologue: if that allocated a stack segment, the function
// would return through __morestack() while the split-stack context of the previous fiber is
// still installed (fiber_context_switch() installs its own one afterwards). GCC accepts the
// attribute only on a declaration that precedes the definition, and then warns about
// noinline if the function is declared inline: hence the template.
template< typename Data >
[[gnu::no_split_stack]] void * switch_fpu( Data & self, Data & to);

template< typename Data >
[[gnu::noinline, gnu::cold]] void * switch_fpu( Data & self, Data & to) {
    // as after a call, `to` gets the current exception flags
    std::uint32_t const value = ( to.mxcsr & 0xffc0) | ( self.mxcsr & 0x3f);
    __asm__ __volatile__( BOOST_CONTEXT_BUILTIN_VEX "ldmxcsr %0" : : "m"( value) );
    __asm__ __volatile__( "fldcw %0" : : "m"( to.x87_cw) );
    return __builtin_fiber_switch( self.state, to.state, & self);
}

// Suspends the current context in `self`, resumes `fctx` and passes `vp` and `fn` to it.
// Returns the context-data of the previous context when the current one is resumed.
[[gnu::always_inline]] inline
context_data * inline_switch( context_data & self, fcontext_t const fctx, void * vp, transfer_t (* fn)( transfer_t) ) {
    self.vp = vp;
    self.fn = fn;
    self.save_fpu();
    context_data & to = * static_cast< context_data * >( fctx);
    // The contexts of a thread usually have the same control words, and loading them is
    // expensive.
    if ( self.same_fpu( to) ) [[likely]] {
        return static_cast< context_data * >( __builtin_fiber_switch( self.state, to.state, & self) );
    }
    return static_cast< context_data * >( switch_fpu( self, to) );
}

// The same function as with the asm statement: returns the fctx of the previous context,
// `vp` and `fn` are updated to the values that it passes.
[[gnu::always_inline]] inline
void * inline_switch( fcontext_t const fctx, void * & vp, transfer_t (* & fn)( transfer_t) ) {
    context_data self;
    context_data * const from = inline_switch( self, fctx, vp, fn);
    vp = from->vp;
    fn = from->fn;
    return from;
}

// at the top of the stack of a context that has not been resumed yet
struct context_start {
    context_data    data;
    void (*         fn)( transfer_t);
};

// The first function of a context. It has no caller: this is the end of the call chain for
// unwinders.
[[noreturn]] BOOST_CONTEXT_BUILTIN_ENTRY inline
void context_entry( void * self, void * previous) {
    context_start * const start = static_cast< context_start * >( self);
    context_data * const from = static_cast< context_data * >( previous);
    transfer_t t = { from, from->vp };
    // ontop_fcontext() on a context that has not been resumed before
    if ( nullptr != from->fn) {
        t = from->fn( t);
    }
    start->fn( t);
    // a context-function must not return
    std::_Exit( 0);
}

inline
fcontext_t make_fcontext( void * sp, std::size_t /* size */, void (* fn)( transfer_t) ) {
    reject_cet_shadow_stack();
    std::uintptr_t const top = ( reinterpret_cast< std::uintptr_t >( sp) - sizeof( context_start) )
            & ~ static_cast< std::uintptr_t >( 15);
    context_start * const start = ::new ( reinterpret_cast< void * >( top) ) context_start;
    start->fn = fn;
    // those of the creating thread
    start->data.save_fpu();
    // the stack of the context begins below this object
    __builtin_fiber_init( start->data.state, start,
                          reinterpret_cast< void (*)( void *, void *) >( & context_entry) );
    return & start->data;
}

}}}}

#undef BOOST_CONTEXT_BUILTIN_ENTRY
#undef BOOST_CONTEXT_BUILTIN_VEX

#endif // BOOST_CONTEXT_DETAIL_FCONTEXT_BUILTIN_H
