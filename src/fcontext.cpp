// SPDX-FileCopyrightText: Copyright 2024 Arm Limited and/or its affiliates <open-source-office@arm.com>
// Distributed under the Boost Software License, Version 1.0.
//    (See accompanying file LICENSE_1_0.txt or copy at
//          http://www.boost.org/LICENSE_1_0.txt)

// This code wraps the plain C asm symbols into properly
// namespaced and mangled C++ symbols that are safe to
// export from a library.

#include <boost/context/detail/fcontext.hpp>

#if defined(BOOST_USE_INLINE_ASM) && defined(__x86_64__) && ! ( defined(__APPLE__) && defined(__MACH__) )

#include <cstdlib>

namespace boost {
namespace context {
namespace detail {

// The inline switch does not maintain the CET shadow stack (the ELF headers reject
// -fcf-protection=return). The shadow stack may still be enabled at run time for objects
// that are not marked compatible (glibc tunable glibc.cpu.x86_shstk=on, ld -z shstk, a
// /CETCOMPAT image on Windows); the first return across a switch would then fault far from
// the cause. RDSSP is a NOP, which leaves the operand zero, unless the shadow stack is
// enabled.
static void reject_cet_shadow_stack() noexcept {
    unsigned long long ssp = 0;
    __asm__ __volatile__( "rdsspq %0" : "+r"( ssp) );
    if ( 0 != ssp) {
        std::abort();
    }
}

}}}

#endif

#if ! defined(BOOST_USE_INLINE_ASM)

extern "C"
boost::context::detail::transfer_t BOOST_CONTEXT_CALLDECL jump_fcontext( boost::context::detail::fcontext_t const to, void * vp);
extern "C"
boost::context::detail::fcontext_t BOOST_CONTEXT_CALLDECL make_fcontext( void * sp, std::size_t size, void (* fn)( boost::context::detail::transfer_t) );

// based on an idea of Giovanni Derreta
extern "C"
boost::context::detail::transfer_t BOOST_CONTEXT_CALLDECL ontop_fcontext( boost::context::detail::fcontext_t const to, void * vp, boost::context::detail::transfer_t (* fn)( boost::context::detail::transfer_t) );

namespace boost {
namespace context {
namespace detail {

transfer_t jump_fcontext( fcontext_t const to, void * vp)
{
    return ::jump_fcontext(to, vp);
}

fcontext_t make_fcontext( void * sp, std::size_t size, void (* fn)( transfer_t) )
{
    return ::make_fcontext(sp, size, fn);
}

transfer_t ontop_fcontext( fcontext_t const to, void * vp, transfer_t (* fn)( transfer_t) )
{
    return ::ontop_fcontext(to, vp, fn);
}
}}}

#elif defined(__x86_64__) && defined(__ELF__) && ! defined(__ILP32__)

// x86_64 SysV ELF. jump_fcontext() and ontop_fcontext() are inline functions, the layout of
// the context-data written by make_fcontext() is described in
// boost/context/detail/fcontext_x86_64_sysv_elf_inline.hpp.

#include <cstddef>
#include <cstdint>

#if defined(__CET__) && ( __CET__ & 1)
# define BOOST_CONTEXT_ENDBR "    endbr64\n"
#else
# define BOOST_CONTEXT_ENDBR
#endif

extern "C" void boost_context_inline_trampoline() __attribute__(( visibility( "hidden") ));

// First code of a context made by make_fcontext(), reached by the switch that resumes it:
//   rsp == E, [E] == context-function (E % 16 == 0), rax == fctx and rsi == vp of the
//   context that left, rcx == its ontop-function or 0.
// Context-function entry requires (rsp + 8) % 16 == 0, its return address is `finish`,
// which exits the process: a context-function must not return.
// `.cfi_undefined rip` makes the frame of the context-function the end of the call chain
// for unwinders.
__asm__(
    ".pushsection .text\n"
    ".globl boost_context_inline_trampoline\n"
    ".hidden boost_context_inline_trampoline\n"
    ".type boost_context_inline_trampoline,@function\n"
    ".align 16\n"
    "boost_context_inline_trampoline:\n"
    "    .cfi_startproc\n"
    "    .cfi_undefined rip\n"
    BOOST_CONTEXT_ENDBR
    "    movq    %rax, %rdi\n"
    // ontop_fcontext() on a context that has not been resumed before
    "    testq   %rcx, %rcx\n"
    "    jz      1f\n"
    "    call    *%rcx\n"
    "    movq    %rax, %rdi\n"
    "    movq    %rdx, %rsi\n"
    "1:\n"
    "    movq    (%rsp), %rax\n"
    "    leaq    .Lboost_context_inline_finish(%rip), %rcx\n"
    "    pushq   %rcx\n"
    "    jmp     *%rax\n"
    "    .cfi_endproc\n"
    ".Lboost_context_inline_finish:\n"
    BOOST_CONTEXT_ENDBR
    // exit code is zero
    "    xorl    %edi, %edi\n"
    "    call    _exit@PLT\n"
    "    hlt\n"
    ".size boost_context_inline_trampoline,.-boost_context_inline_trampoline\n"
    ".popsection\n");

#undef BOOST_CONTEXT_ENDBR

namespace boost {
namespace context {
namespace detail {

fcontext_t make_fcontext( void * sp, std::size_t /* size */, void (* fn)( transfer_t) )
{
    reject_cet_shadow_stack();
    // shift address to the lower 16 byte boundary
    std::uintptr_t const top = reinterpret_cast< std::uintptr_t >( sp) & ~ static_cast< std::uintptr_t >( 15);
    // stack-pointer of the new context when the trampoline is entered; the slot holds the
    // context-function
    std::uintptr_t * const entry = reinterpret_cast< std::uintptr_t * >( top - 0x10);
    // context-data, laid out as the asm statement in inline_switch() expects it
    std::uintptr_t * const data = reinterpret_cast< std::uintptr_t * >(
            top - 0x10 - BOOST_CONTEXT_INLINE_FRAME_SIZE);

    // MMX control- and status-word and x87 control-word of the creating thread
    __asm__ __volatile__(
        "stmxcsr  0x0(%0)\n\t"
        "fnstcw   0x4(%0)"
        : : "r"( data) : "memory");
#if defined(BOOST_CONTEXT_TLS_STACK_PROTECTOR) || defined(__linux__)
    // Stack guard of the creating thread. The switch restores it into the TLS record only if
    // the user of the library defines BOOST_CONTEXT_TLS_STACK_PROTECTOR, which does not have
    // to match the flags of this file. So it is always provided where the TLS slot is known.
    std::uintptr_t guard;
    __asm__ __volatile__( "movq %%fs:0x28, %0" : "=r"( guard) );
    data[1] = guard;
#endif
    // null frame-pointer terminator
    data[2] = 0;
    // resume address: entered by jump_fcontext() and ontop_fcontext()
    data[3] = reinterpret_cast< std::uintptr_t >( & boost_context_inline_trampoline);
    // context-function
    entry[0] = reinterpret_cast< std::uintptr_t >( fn);

    return reinterpret_cast< fcontext_t >( data);
}

}}}

#else // BOOST_USE_INLINE_ASM, architectures other than x86_64

// All targets except x86_64 SysV ELF (LP64): SysV/AAPCS ELF and ARM AAPCS Mach-O/PE.
// jump_fcontext() and ontop_fcontext() are inline functions, the layout of the
// context-data written by make_fcontext() is described in
// boost/context/detail/fcontext_<arch>_<abi>_<format>_inline.hpp.

#include <cstddef>
#include <cstdint>
#if defined(_WIN32)
# include <cstdlib>
#else
# include <unistd.h>
#endif

// Hidden visibility is not an attribute of PE symbols
#if defined(_WIN32) || defined(__CYGWIN__)
# define BOOST_CONTEXT_INLINE_HIDDEN
#else
# define BOOST_CONTEXT_INLINE_HIDDEN __attribute__(( visibility( "hidden")))
#endif

// A context made by make_fcontext() enters boost_context_inline_trampoline with the
// contract registers of the switch (fctx, vp and fn of the context that left) and its
// context-function in a frame slot (arm64 PE: in x19). The trampoline loads it and calls
// this helper with the C calling convention, so the context-function and the pending ontop
// call are ordinary C++ calls.
extern "C" BOOST_NORETURN void BOOST_CONTEXT_CALLDECL boost_context_inline_entry(
        void * fctx, void * vp, boost::context::detail::transfer_t (* fn)( boost::context::detail::transfer_t),
        void (* ctxfn)( boost::context::detail::transfer_t) )
        noexcept BOOST_CONTEXT_INLINE_HIDDEN __attribute__(( used));
extern "C" BOOST_NORETURN void BOOST_CONTEXT_CALLDECL boost_context_inline_entry(
        void * fctx, void * vp, boost::context::detail::transfer_t (* fn)( boost::context::detail::transfer_t),
        void (* ctxfn)( boost::context::detail::transfer_t) ) noexcept {
    boost::context::detail::transfer_t t = { fctx, vp };
    if ( nullptr != fn) {
        t = fn( t);
    }
    ctxfn( t);
#if defined(_WIN32)
    std::_Exit( 0);
#else
    ::_exit( 0);
#endif
}

// clang-cl parses file-scope asm in Intel syntax (-x86-asm-syntax=intel)
#if defined(_MSC_VER) && ( defined(__i386__) || defined(__x86_64__) )
# define BOOST_CONTEXT_INLINE_ASM_ATT_BEGIN ".att_syntax\n"
# define BOOST_CONTEXT_INLINE_ASM_ATT_END ".intel_syntax noprefix\n"
#else
# define BOOST_CONTEXT_INLINE_ASM_ATT_BEGIN
# define BOOST_CONTEXT_INLINE_ASM_ATT_END
#endif

// Code address of the trampoline. A data symbol, so its address is a code address on
// ELFv1 as well.
extern "C" char const boost_context_inline_trampoline[] BOOST_CONTEXT_INLINE_HIDDEN;

#if defined(__i386__) && defined(__ELF__)

# if defined(__CET__) && ( __CET__ & 1)
#  define BOOST_CONTEXT_ENDBR "    endbr32\n"
# else
#  define BOOST_CONTEXT_ENDBR
# endif

// First code of a context made by make_fcontext(), reached by the switch that resumes it:
//   esp == E, [E] == context-function (E % 16 == 0), eax == fctx and esi == vp of the
//   context that left, ecx == its ontop-function or 0.
// `.cfi_undefined 8` makes the frame of the context-function the end of the call chain
// for unwinders.
__asm__(
    ".pushsection .text\n"
    ".globl boost_context_inline_trampoline\n"
    ".hidden boost_context_inline_trampoline\n"
    ".type boost_context_inline_trampoline,@function\n"
    ".p2align 4\n"
    "boost_context_inline_trampoline:\n"
    "    .cfi_startproc\n"
    "    .cfi_undefined 8\n"
    BOOST_CONTEXT_ENDBR
    "    movl    (%esp), %edx\n"
    "    pushl   %edx\n"
    "    pushl   %ecx\n"
    "    pushl   %esi\n"
    "    pushl   %eax\n"
    "    call    boost_context_inline_entry\n"
    "    hlt\n"
    "    .cfi_endproc\n"
    ".size boost_context_inline_trampoline,.-boost_context_inline_trampoline\n"
    ".popsection\n");

# undef BOOST_CONTEXT_ENDBR

namespace boost {
namespace context {
namespace detail {

fcontext_t make_fcontext( void * sp, std::size_t /* size */, void (* fn)( transfer_t) )
{
    // shift address to the lower 16 byte boundary
    std::uintptr_t const top = reinterpret_cast< std::uintptr_t >( sp) & ~ static_cast< std::uintptr_t >( 15);
    // stack-pointer of the new context when the trampoline is entered; the slot holds the
    // context-function
    std::uintptr_t * const entry = reinterpret_cast< std::uintptr_t * >( top - 0x10);
    // context-data, laid out as the asm statement in inline_switch() expects it
    std::uintptr_t * const data = reinterpret_cast< std::uintptr_t * >(
            top - 0x10 - BOOST_CONTEXT_INLINE_FRAME_SIZE);

    // MMX control- and status-word and x87 control-word of the creating thread
    __asm__ __volatile__(
        "stmxcsr  0x0(%0)\n\t"
        "fnstcw   0x4(%0)"
        : : "r"( data) : "memory");
#if defined(BOOST_CONTEXT_TLS_STACK_PROTECTOR) || defined(__linux__)
    // Stack guard of the creating thread. The switch restores it into the TLS record only if
    // the user of the library defines BOOST_CONTEXT_TLS_STACK_PROTECTOR, which does not have
    // to match the flags of this file. So it is always provided where the TLS slot is known.
    std::uintptr_t guard;
    __asm__ __volatile__( "movl %%gs:0x14, %0" : "=r"( guard) );
    data[2] = guard;
#endif
    // null frame-pointer terminator
    data[3] = 0;
    // resume address: entered by jump_fcontext() and ontop_fcontext()
    data[4] = reinterpret_cast< std::uintptr_t >( boost_context_inline_trampoline);
    // context-function
    entry[0] = reinterpret_cast< std::uintptr_t >( fn);

    return reinterpret_cast< fcontext_t >( data);
}

}}}

#elif defined(__i386__) && defined(_WIN32)

// i386 MS PE. The context-function is at E where the trampoline loads it.
__asm__(
    BOOST_CONTEXT_INLINE_ASM_ATT_BEGIN
    ".text\n"
    ".def _boost_context_inline_trampoline; .scl 2; .type 32; .endef\n"
    ".globl _boost_context_inline_trampoline\n"
    ".p2align 4\n"
    "_boost_context_inline_trampoline:\n"
    "    movl    (%esp), %edx\n"
    "    pushl   %edx\n"
    "    pushl   %ecx\n"
    "    pushl   %ebx\n"
    "    pushl   %eax\n"
    "    call    _boost_context_inline_entry\n"
    "    hlt\n"
    BOOST_CONTEXT_INLINE_ASM_ATT_END);

namespace boost {
namespace context {
namespace detail {

fcontext_t make_fcontext( void * sp, std::size_t size, void (* fn)( transfer_t) )
{
    // shift address to the lower 16 byte boundary
    std::uintptr_t const top = reinterpret_cast< std::uintptr_t >( sp) & ~ static_cast< std::uintptr_t >( 15);
    // stack-pointer of the new context when the trampoline is entered; the slot holds the
    // context-function
    std::uintptr_t * const entry = reinterpret_cast< std::uintptr_t * >( top - 0x10);
    // SEH record of the new context. It ends below StackBase: if the last record of the chain
    // reaches up to StackBase, Windows calls no handler for an exception (seen on Windows
    // Server 2022; Windows Server validates the chain by default, SEHOP).
    std::uintptr_t * const record = reinterpret_cast< std::uintptr_t * >( top - 0xc);
    // context-data, laid out as the asm statement in inline_switch() expects it
    std::uintptr_t * const data = reinterpret_cast< std::uintptr_t * >(
            top - 0x10 - BOOST_CONTEXT_INLINE_FRAME_SIZE);

    // MMX control- and status-word and x87 control-word of the creating thread
    __asm__ __volatile__(
        "stmxcsr  0x0(%0)\n\t"
        "fnstcw   0x4(%0)"
        : : "r"( data) : "memory");
    // null frame-pointer terminator
    data[2] = 0;
    // resume address: entered by jump_fcontext() and ontop_fcontext()
    data[3] = reinterpret_cast< std::uintptr_t >( boost_context_inline_trampoline);
    // terminal SEH record (SEHOP)
    std::uintptr_t * seh;
    __asm__ __volatile__( "movl %%fs:0x0, %0" : "=r"( seh) );
    while ( 0xffffffffu != seh[0]) {
        seh = reinterpret_cast< std::uintptr_t * >( seh[0]);
    }
    record[0] = 0xffffffffu;
    record[1] = seh[1];
    // TIB fields of the new context
    data[4] = reinterpret_cast< std::uintptr_t >( record);
    data[5] = reinterpret_cast< std::uintptr_t >( sp);
    data[6] = data[7] = reinterpret_cast< std::uintptr_t >( sp) - size;
    data[8] = 0;
    // esi
    data[9] = 0;
    // context-function
    entry[0] = reinterpret_cast< std::uintptr_t >( fn);

    return reinterpret_cast< fcontext_t >( data);
}

}}}

#elif defined(__x86_64__) && defined(__APPLE__) && defined(__MACH__)

// x86_64 SysV Mach-O. The context-function is at E where the trampoline loads it.
__asm__(
    ".pushsection __TEXT,__text,regular,pure_instructions\n"
    ".globl _boost_context_inline_trampoline\n"
    ".private_extern _boost_context_inline_trampoline\n"
    ".p2align 4\n"
    "_boost_context_inline_trampoline:\n"
    "    .cfi_startproc\n"
    "    .cfi_undefined rip\n"
    "    movq    %rax, %rdi\n"
    "    movq    %rcx, %rdx\n"
    "    movq    (%rsp), %rcx\n"
    "    call    _boost_context_inline_entry\n"
    "    hlt\n"
    "    .cfi_endproc\n"
    ".popsection\n");

namespace boost {
namespace context {
namespace detail {

fcontext_t make_fcontext( void * sp, std::size_t /* size */, void (* fn)( transfer_t) )
{
    // shift address to the lower 16 byte boundary
    std::uintptr_t const top = reinterpret_cast< std::uintptr_t >( sp) & ~ static_cast< std::uintptr_t >( 15);
    // stack-pointer of the new context when the trampoline is entered; the slot holds the
    // context-function
    std::uintptr_t * const entry = reinterpret_cast< std::uintptr_t * >( top - 0x10);
    // context-data, laid out as the asm statement in inline_switch() expects it
    std::uintptr_t * const data = reinterpret_cast< std::uintptr_t * >(
            top - 0x10 - BOOST_CONTEXT_INLINE_FRAME_SIZE);

    // MMX control- and status-word and x87 control-word of the creating thread
    __asm__ __volatile__(
        "stmxcsr  0x0(%0)\n\t"
        "fnstcw   0x4(%0)"
        : : "r"( data) : "memory");
    // no TLS stack guard on Darwin
    data[1] = 0;
    // null frame-pointer terminator
    data[2] = 0;
    // resume address: entered by jump_fcontext() and ontop_fcontext()
    data[3] = reinterpret_cast< std::uintptr_t >( boost_context_inline_trampoline);
    // context-function
    entry[0] = reinterpret_cast< std::uintptr_t >( fn);

    return reinterpret_cast< fcontext_t >( data);
}

}}}

#elif defined(__x86_64__) && ( defined(_WIN32) || defined(__CYGWIN__) )

// x86_64 MS PE. The context-function is at E + 8, where the trampoline loads it.
__asm__(
    BOOST_CONTEXT_INLINE_ASM_ATT_BEGIN
    ".text\n"
    ".def boost_context_inline_trampoline; .scl 2; .type 32; .endef\n"
    ".globl boost_context_inline_trampoline\n"
    ".p2align 4\n"
    ".seh_proc boost_context_inline_trampoline\n"
    "boost_context_inline_trampoline:\n"
    "    subq    $0x20, %rsp\n"
    "    .seh_stackalloc 0x20\n"
    "    .seh_endprologue\n"
    "    movq    %rcx, %r8\n"
    "    movq    %rax, %rcx\n"
    "    movq    %rsi, %rdx\n"
    "    movq    0x28(%rsp), %r9\n"
    "    call    boost_context_inline_entry\n"
    "    hlt\n"
    ".seh_endproc\n"
    BOOST_CONTEXT_INLINE_ASM_ATT_END);

namespace boost {
namespace context {
namespace detail {

fcontext_t make_fcontext( void * sp, std::size_t size, void (* fn)( transfer_t) )
{
    reject_cet_shadow_stack();
    // shift address to the lower 16 byte boundary
    std::uintptr_t const top = reinterpret_cast< std::uintptr_t >( sp) & ~ static_cast< std::uintptr_t >( 15);
    // stack-pointer of the new context when the trampoline is entered; the return-address
    // slot terminates stack walks and the next slot holds the context-function
    std::uintptr_t * const entry = reinterpret_cast< std::uintptr_t * >( top - 0x10);
    // context-data, laid out as the asm statement in inline_switch() expects it
    std::uintptr_t * const data = reinterpret_cast< std::uintptr_t * >(
            top - 0x10 - BOOST_CONTEXT_INLINE_FRAME_SIZE);

    // MMX control- and status-word and x87 control-word of the creating thread
    __asm__ __volatile__(
        "stmxcsr  0x0(%0)\n\t"
        "fnstcw   0x4(%0)"
        : : "r"( data) : "memory");
    // null frame-pointer terminator
    data[1] = 0;
    // resume address: entered by jump_fcontext() and ontop_fcontext()
    data[2] = reinterpret_cast< std::uintptr_t >( boost_context_inline_trampoline);
    // TEB fields of the new context
    data[3] = reinterpret_cast< std::uintptr_t >( sp);
    data[4] = data[5] = reinterpret_cast< std::uintptr_t >( sp) - size;
    data[6] = 0;
    // return-address terminator and context-function of the new context
    entry[0] = 0;
    entry[1] = reinterpret_cast< std::uintptr_t >( fn);

    return reinterpret_cast< fcontext_t >( data);
}

}}}

#elif defined(__x86_64__) && defined(__ELF__) && defined(__ILP32__)

// x86_64 x32 ELF. The context-function is at E where the trampoline loads it.
# if defined(__CET__) && ( __CET__ & 1)
#  define BOOST_CONTEXT_ENDBR "    endbr64\n"
# else
#  define BOOST_CONTEXT_ENDBR
# endif

__asm__(
    ".pushsection .text\n"
    ".globl boost_context_inline_trampoline\n"
    ".hidden boost_context_inline_trampoline\n"
    ".type boost_context_inline_trampoline,@function\n"
    ".p2align 4\n"
    "boost_context_inline_trampoline:\n"
    "    .cfi_startproc\n"
    "    .cfi_undefined rip\n"
    BOOST_CONTEXT_ENDBR
    "    movl    %eax, %edi\n"
    "    movl    %esi, %esi\n"
    "    movl    %ecx, %edx\n"
    "    movl    (%rsp), %ecx\n"
    "    call    boost_context_inline_entry\n"
    "    hlt\n"
    "    .cfi_endproc\n"
    ".size boost_context_inline_trampoline,.-boost_context_inline_trampoline\n"
    ".popsection\n");

# undef BOOST_CONTEXT_ENDBR

namespace boost {
namespace context {
namespace detail {

fcontext_t make_fcontext( void * sp, std::size_t /* size */, void (* fn)( transfer_t) )
{
    reject_cet_shadow_stack();
    // shift address to the lower 16 byte boundary
    std::uintptr_t const top = reinterpret_cast< std::uintptr_t >( sp) & ~ static_cast< std::uintptr_t >( 15);
    // stack-pointer of the new context when the trampoline is entered; the slot holds the
    // context-function
    std::uint64_t * const entry = reinterpret_cast< std::uint64_t * >( top - 0x10);
    // context-data, laid out as the asm statement in inline_switch() expects it
    std::uint64_t * const data = reinterpret_cast< std::uint64_t * >(
            top - 0x10 - BOOST_CONTEXT_INLINE_FRAME_SIZE);

    // MMX control- and status-word and x87 control-word of the creating thread
    std::uint32_t * const fpu = reinterpret_cast< std::uint32_t * >( data);
    __asm__ __volatile__(
        "stmxcsr  %0\n\t"
        "fnstcw   %1"
        : "=m"( fpu[0]), "=m"( * reinterpret_cast< std::uint16_t * >( fpu + 1)) );
#if defined(BOOST_CONTEXT_TLS_STACK_PROTECTOR) || defined(__linux__)
    // Stack guard of the creating thread. The switch restores it into the TLS record only if
    // the user of the library defines BOOST_CONTEXT_TLS_STACK_PROTECTOR, which does not have
    // to match the flags of this file. So it is always provided where the TLS slot is known.
    std::uint32_t guard;
    __asm__ __volatile__(
        "movl  %%fs:" BOOST_CONTEXT_INLINE_TLS_GUARD_OFFSET ", %0"
        : "=r"( guard) );
    data[1] = guard;
#endif
    // null frame-pointer terminator
    data[2] = 0;
    // resume address: entered by jump_fcontext() and ontop_fcontext()
    data[3] = reinterpret_cast< std::uintptr_t >( boost_context_inline_trampoline);
    // context-function
    entry[0] = reinterpret_cast< std::uintptr_t >( fn);

    return reinterpret_cast< fcontext_t >( data);
}

}}}

#elif defined(__powerpc64__) && defined(__ELF__)

// ppc64 SysV ELF (ELFv1 and ELFv2) only. The context-function is at E + 112, where the
// trampoline loads it; E - 128 leaves room for the linkage and parameter save areas of the
// helper's frame.
__asm__(
    ".pushsection .text\n"
    ".globl boost_context_inline_trampoline\n"
    ".hidden boost_context_inline_trampoline\n"
    ".p2align 4\n"
    "boost_context_inline_trampoline:\n"
    "    .cfi_startproc\n"
    "    .cfi_undefined 65\n"
    "    ld %r6, 112(%r1)\n"
    "    bl boost_context_inline_entry\n"
    "    nop\n"
    "    trap\n"
    "    .cfi_endproc\n"
    ".size boost_context_inline_trampoline,.-boost_context_inline_trampoline\n"
    ".popsection\n");

namespace boost {
namespace context {
namespace detail {

fcontext_t make_fcontext( void * sp, std::size_t /* size */, void (* fn)( transfer_t) )
{
    // shift address to the lower 16 byte boundary
    std::uintptr_t const top = reinterpret_cast< std::uintptr_t >( sp) & ~ static_cast< std::uintptr_t >( 15);
    // stack-pointer of the new context when the trampoline is entered; the slot at E + 112
    // holds the context-function
    std::uintptr_t const E = top - 128;
    std::uintptr_t * const entry = reinterpret_cast< std::uintptr_t * >( E);
    // context-data, laid out as the asm statement in inline_switch() expects it
    std::uintptr_t * const data = reinterpret_cast< std::uintptr_t * >(
            E - BOOST_CONTEXT_INLINE_FRAME_SIZE);

    // TOC pointer of this module
    std::uintptr_t toc;
    __asm__ __volatile__( "mr %0, %%r2" : "=r"( toc) );
    data[0] = 0;
    data[1] = toc;
    data[2] = 0;
    data[3] = 0;
    data[4] = reinterpret_cast< std::uintptr_t >( boost_context_inline_trampoline);
    // null back chain and context-function of the trampoline frame
    entry[0] = 0;
    entry[14] = reinterpret_cast< std::uintptr_t >( fn);

    return reinterpret_cast< fcontext_t >( data);
}

}}}

#elif defined(__riscv) && ( __riscv_xlen == 64)

// riscv64 SysV ELF. The context-function is at E where the trampoline loads it.
__asm__(
    ".pushsection .text\n"
    ".globl boost_context_inline_trampoline\n"
    ".hidden boost_context_inline_trampoline\n"
    ".type boost_context_inline_trampoline,@function\n"
    ".p2align 4\n"
    "boost_context_inline_trampoline:\n"
    "    .cfi_startproc\n"
    "    .cfi_undefined 1\n"
    "    ld a3, 0(sp)\n"
    "    call boost_context_inline_entry\n"
    "    unimp\n"
    "    .cfi_endproc\n"
    ".size boost_context_inline_trampoline,.-boost_context_inline_trampoline\n"
    ".popsection\n");

namespace boost {
namespace context {
namespace detail {

fcontext_t make_fcontext( void * sp, std::size_t /* size */, void (* fn)( transfer_t) )
{
    // shift address to the lower 16 byte boundary
    std::uintptr_t const top = reinterpret_cast< std::uintptr_t >( sp) & ~ static_cast< std::uintptr_t >( 15);
    // stack-pointer of the new context when the trampoline is entered; the slot holds the
    // context-function
    std::uintptr_t const E = top - 16;
    std::uintptr_t * const entry = reinterpret_cast< std::uintptr_t * >( E);
    // context-data, laid out as the asm statement in inline_switch() expects it
    std::uintptr_t * const data = reinterpret_cast< std::uintptr_t * >(
            E - BOOST_CONTEXT_INLINE_FRAME_SIZE);

    data[0] = 0;
    data[1] = reinterpret_cast< std::uintptr_t >( boost_context_inline_trampoline);
    // saved s1
    data[2] = 0;
    entry[0] = reinterpret_cast< std::uintptr_t >( fn);

    return reinterpret_cast< fcontext_t >( data);
}

}}}

#elif defined(__s390x__)

// s390x SysV ELF. E - 176 leaves room for the 160 byte register save area of the helper's
// frame; the context-function is at E + 160 where the trampoline loads it.
__asm__(
    ".pushsection .text\n"
    ".globl boost_context_inline_trampoline\n"
    ".hidden boost_context_inline_trampoline\n"
    ".type boost_context_inline_trampoline,@function\n"
    ".p2align 4\n"
    "boost_context_inline_trampoline:\n"
    "    .cfi_startproc\n"
    "    .cfi_undefined 14\n"
    "    lg %r5, 160(%r15)\n"
    "    brasl %r14, boost_context_inline_entry\n"
    "    .long 0\n"
    "    .cfi_endproc\n"
    ".size boost_context_inline_trampoline,.-boost_context_inline_trampoline\n"
    ".popsection\n");

namespace boost {
namespace context {
namespace detail {

fcontext_t make_fcontext( void * sp, std::size_t /* size */, void (* fn)( transfer_t) )
{
    // shift address to the lower 16 byte boundary
    std::uintptr_t const top = reinterpret_cast< std::uintptr_t >( sp) & ~ static_cast< std::uintptr_t >( 15);
    // stack-pointer of the new context when the trampoline is entered; the slot at E + 160
    // holds the context-function
    std::uintptr_t const E = top - 176;
    std::uintptr_t * const entry = reinterpret_cast< std::uintptr_t * >( E);
    // context-data, laid out as the asm statement in inline_switch() expects it
    std::uintptr_t * const data = reinterpret_cast< std::uintptr_t * >(
            E - BOOST_CONTEXT_INLINE_FRAME_SIZE);

    data[0] = 0;
    data[1] = 0;
    data[2] = 0;
    data[3] = reinterpret_cast< std::uintptr_t >( boost_context_inline_trampoline);
    // floating point control register of the creating thread
    std::uint32_t fpc;
    __asm__ __volatile__( "stfpc %0" : "=m"( fpc) );
    *reinterpret_cast< std::uint32_t * >( reinterpret_cast< char * >( data) + 32) = fpc;
    // null back chain and context-function of the trampoline frame
    entry[0] = 0;
    entry[20] = reinterpret_cast< std::uintptr_t >( fn);

    return reinterpret_cast< fcontext_t >( data);
}

}}}

#elif defined(__powerpc__) && defined(__ELF__)

// ppc32 SysV ELF only. The context-function is at E + 8, where the trampoline loads it;
// E - 16 leaves room for the linkage area of the helper's frame.
__asm__(
    ".pushsection .text\n"
    ".globl boost_context_inline_trampoline\n"
    ".hidden boost_context_inline_trampoline\n"
    ".type boost_context_inline_trampoline,@function\n"
    ".p2align 4\n"
    "boost_context_inline_trampoline:\n"
    "    .cfi_startproc\n"
    "    .cfi_undefined 65\n"
    "    lwz %r6, 8(%r1)\n"
    "    bl boost_context_inline_entry\n"
    "    trap\n"
    "    .cfi_endproc\n"
    ".size boost_context_inline_trampoline,.-boost_context_inline_trampoline\n"
    ".popsection\n");

namespace boost {
namespace context {
namespace detail {

fcontext_t make_fcontext( void * sp, std::size_t /* size */, void (* fn)( transfer_t) )
{
    // shift address to the lower 16 byte boundary
    std::uintptr_t const top = reinterpret_cast< std::uintptr_t >( sp) & ~ static_cast< std::uintptr_t >( 15);
    // stack-pointer of the new context when the trampoline is entered; the slot at E + 8
    // holds the context-function
    std::uintptr_t const E = top - 16;
    std::uintptr_t * const entry = reinterpret_cast< std::uintptr_t * >( E);
    // context-data, laid out as the asm statement in inline_switch() expects it
    std::uintptr_t * const data = reinterpret_cast< std::uintptr_t * >(
            E - BOOST_CONTEXT_INLINE_FRAME_SIZE);
    char * const bytes = reinterpret_cast< char * >( data);

    data[0] = 0;
    data[1] = 0;
#if ! defined(_SOFT_FLOAT) && ! defined(__NO_FPRS__)
    // floating point control register of the creating thread at byte offset 8
    std::uint64_t fpscr;
    __asm__ __volatile__( "mffs %%f0\n\tstfd %%f0, %0" : "=m"( fpscr) : : "fr0", "memory" );
    *reinterpret_cast< std::uint64_t * >( bytes + 8) = fpscr;
#else
    *reinterpret_cast< std::uint64_t * >( bytes + 8) = 0;
#endif
    data[4] = 0;
    data[5] = 0;
    data[6] = reinterpret_cast< std::uintptr_t >( boost_context_inline_trampoline);
    // null back chain and context-function of the trampoline frame
    entry[0] = 0;
    entry[2] = reinterpret_cast< std::uintptr_t >( fn);

    return reinterpret_cast< fcontext_t >( data);
}

}}}

#elif defined(_AIX) && defined(__powerpc64__)

// ppc64 SysV XCOFF (AIX). The context-function is at E + 112, where the embedded
// trampoline loads it; E - 128 leaves room for the linkage and parameter save areas of the
// helper's frame. The trampoline is part of the asm statement below: Clang's AIX
// integrated assembler does not support the file-scope section and symbol directives of
// the ELF target.
namespace boost {
namespace context {
namespace detail {

fcontext_t make_fcontext( void * sp, std::size_t /* size */, void (* fn)( transfer_t) )
{
    // shift address to the lower 16 byte boundary
    std::uintptr_t const top = reinterpret_cast< std::uintptr_t >( sp) & ~ static_cast< std::uintptr_t >( 15);
    // stack-pointer of the new context when the trampoline is entered; the slot at E + 112
    // holds the context-function
    std::uintptr_t const E = top - 128;
    std::uintptr_t * const entry = reinterpret_cast< std::uintptr_t * >( E);
    // context-data, laid out as the asm statement in inline_switch() expects it
    std::uintptr_t * const data = reinterpret_cast< std::uintptr_t * >(
            E - BOOST_CONTEXT_INLINE_FRAME_SIZE);

    // TOC pointer of this module
    std::uintptr_t toc;
    __asm__ __volatile__( "mr %0, 2" : "=r"( toc) );
    data[0] = 0;
    data[1] = toc;
    data[2] = 0;
    data[3] = 0;
    // code address of the trampoline embedded in the asm statement below
    std::uintptr_t tramp;
    __asm__ __volatile__(
        "bcl   20, 31, L..bc_mk%=\n\t"
        "L..bc_mk%=:\n\t"
        "mflr  %0\n\t"
        "addi  %0, %0, L..bc_tr%=-L..bc_mk%=\n\t"
        "b     L..bc_end%=\n\t"
        "L..bc_tr%=:\n\t"
        "ld    6, 112(1)\n\t"
        "bl    .boost_context_inline_entry\n\t"
        "nop\n\t"
        "trap\n\t"
        "L..bc_end%=:"
        : "=b"( tramp) : : "lr");
    data[4] = tramp;
    // null back chain and context-function of the trampoline frame
    entry[0] = 0;
    entry[14] = reinterpret_cast< std::uintptr_t >( fn);

    return reinterpret_cast< fcontext_t >( data);
}

}}}

#elif defined(_AIX)

// ppc32 SysV XCOFF (AIX). The context-function is at E + 56, where the embedded
// trampoline loads it; E - 64 leaves room for the 24 byte linkage and 32 byte parameter
// save areas of the helper's frame. The trampoline is part of the asm statement below:
// Clang's AIX integrated assembler does not support the file-scope section and symbol
// directives of the ELF target.
namespace boost {
namespace context {
namespace detail {

fcontext_t make_fcontext( void * sp, std::size_t /* size */, void (* fn)( transfer_t) )
{
    // shift address to the lower 16 byte boundary
    std::uintptr_t const top = reinterpret_cast< std::uintptr_t >( sp) & ~ static_cast< std::uintptr_t >( 15);
    // stack-pointer of the new context when the trampoline is entered; the slot at E + 56
    // holds the context-function
    std::uintptr_t const E = top - 64;
    std::uintptr_t * const entry = reinterpret_cast< std::uintptr_t * >( E);
    // context-data, laid out as the asm statement in inline_switch() expects it
    std::uintptr_t * const data = reinterpret_cast< std::uintptr_t * >(
            E - BOOST_CONTEXT_INLINE_FRAME_SIZE);
    char * const bytes = reinterpret_cast< char * >( data);

    // TOC pointer of this module
    std::uintptr_t toc;
    __asm__ __volatile__( "mr %0, 2" : "=r"( toc) );
    data[0] = 0;
    data[1] = toc;
#if ! defined(_SOFT_FLOAT) && ! defined(__NO_FPRS__)
    // floating point control register of the creating thread at byte offset 8
    std::uint64_t fpscr;
    __asm__ __volatile__( "mffs 0\n\tstfd 0, %0" : "=m"( fpscr) : : "fr0", "memory" );
    *reinterpret_cast< std::uint64_t * >( bytes + 8) = fpscr;
#else
    *reinterpret_cast< std::uint64_t * >( bytes + 8) = 0;
#endif
    data[4] = 0;
    data[5] = 0;
    // code address of the trampoline embedded in the asm statement below
    std::uintptr_t tramp;
    __asm__ __volatile__(
        "bcl   20, 31, L..bc_mk%=\n\t"
        "L..bc_mk%=:\n\t"
        "mflr  %0\n\t"
        "addi  %0, %0, L..bc_tr%=-L..bc_mk%=\n\t"
        "b     L..bc_end%=\n\t"
        "L..bc_tr%=:\n\t"
        "lwz   6, 56(1)\n\t"
        "bl    .boost_context_inline_entry\n\t"
        "nop\n\t"
        "trap\n\t"
        "L..bc_end%=:"
        : "=b"( tramp) : : "lr");
    data[6] = tramp;
    // null back chain and context-function of the trampoline frame
    entry[0] = 0;
    entry[14] = reinterpret_cast< std::uintptr_t >( fn);

    return reinterpret_cast< fcontext_t >( data);
}

}}}

#elif defined(__APPLE__) && defined(__MACH__) && defined(__ppc64__)

// ppc64 SysV Mach-O. The context-function is at E + 112, where the embedded trampoline
// loads it; E - 128 leaves room for the linkage and parameter save areas of the helper's
// frame. The trampoline is part of the asm statement below and addressed PC-relatively.
namespace boost {
namespace context {
namespace detail {

fcontext_t make_fcontext( void * sp, std::size_t /* size */, void (* fn)( transfer_t) )
{
    // shift address to the lower 16 byte boundary
    std::uintptr_t const top = reinterpret_cast< std::uintptr_t >( sp) & ~ static_cast< std::uintptr_t >( 15);
    // stack-pointer of the new context when the trampoline is entered; the slot at E + 112
    // holds the context-function
    std::uintptr_t const E = top - 128;
    std::uintptr_t * const entry = reinterpret_cast< std::uintptr_t * >( E);
    // context-data, laid out as the asm statement in inline_switch() expects it
    std::uintptr_t * const data = reinterpret_cast< std::uintptr_t * >(
            E - BOOST_CONTEXT_INLINE_FRAME_SIZE);

    data[0] = 0;
    data[1] = 0;
    data[2] = 0;
    data[3] = 0;
    // code address of the trampoline embedded in the asm statement below
    std::uintptr_t tramp;
    __asm__ __volatile__(
        "bcl   20, 31, Lbc_mk%=\n\t"
        "Lbc_mk%=:\n\t"
        "mflr  %0\n\t"
        "addi  %0, %0, lo16(Lbc_tr%=-Lbc_mk%=)\n\t"
        "b     Lbc_end%=\n\t"
        "Lbc_tr%=:\n\t"
        "ld    r6, 112(r1)\n\t"
        "bl    _boost_context_inline_entry\n\t"
        "trap\n\t"
        "Lbc_end%=:"
        : "=b"( tramp) : : "lr");
    data[4] = tramp;
    // null back chain and context-function of the trampoline frame
    entry[0] = 0;
    entry[14] = reinterpret_cast< std::uintptr_t >( fn);

    return reinterpret_cast< fcontext_t >( data);
}

}}}

#elif defined(__APPLE__) && defined(__MACH__) && defined(__ppc__)

// ppc32 SysV Mach-O. The context-function is at E + 56, where the embedded trampoline
// loads it; E - 64 leaves room for the 24 byte linkage and 32 byte parameter save areas
// of the helper's frame. The trampoline is part of the asm statement below and addressed
// PC-relatively.
namespace boost {
namespace context {
namespace detail {

fcontext_t make_fcontext( void * sp, std::size_t /* size */, void (* fn)( transfer_t) )
{
    // shift address to the lower 16 byte boundary
    std::uintptr_t const top = reinterpret_cast< std::uintptr_t >( sp) & ~ static_cast< std::uintptr_t >( 15);
    // stack-pointer of the new context when the trampoline is entered; the slot at E + 56
    // holds the context-function
    std::uintptr_t const E = top - 64;
    std::uintptr_t * const entry = reinterpret_cast< std::uintptr_t * >( E);
    // context-data, laid out as the asm statement in inline_switch() expects it
    std::uintptr_t * const data = reinterpret_cast< std::uintptr_t * >(
            E - BOOST_CONTEXT_INLINE_FRAME_SIZE);
    char * const bytes = reinterpret_cast< char * >( data);

    data[0] = 0;
    data[1] = 0;
#if ! defined(_SOFT_FLOAT) && ! defined(__NO_FPRS__)
    // floating point control register of the creating thread at byte offset 8
    std::uint64_t fpscr;
    __asm__ __volatile__( "mffs f0\n\tstfd f0, %0" : "=m"( fpscr) : : "fr0", "memory" );
    *reinterpret_cast< std::uint64_t * >( bytes + 8) = fpscr;
#else
    *reinterpret_cast< std::uint64_t * >( bytes + 8) = 0;
#endif
    data[4] = 0;
    data[5] = 0;
    // code address of the trampoline embedded in the asm statement below
    std::uintptr_t tramp;
    __asm__ __volatile__(
        "bcl   20, 31, Lbc_mk%=\n\t"
        "Lbc_mk%=:\n\t"
        "mflr  %0\n\t"
        "addi  %0, %0, lo16(Lbc_tr%=-Lbc_mk%=)\n\t"
        "b     Lbc_end%=\n\t"
        "Lbc_tr%=:\n\t"
        "lwz   r6, 56(r1)\n\t"
        "bl    _boost_context_inline_entry\n\t"
        "trap\n\t"
        "Lbc_end%=:"
        : "=b"( tramp) : : "lr");
    data[6] = tramp;
    // null back chain and context-function of the trampoline frame
    entry[0] = 0;
    entry[14] = reinterpret_cast< std::uintptr_t >( fn);

    return reinterpret_cast< fcontext_t >( data);
}

}}}

#elif defined(__sparc__) && defined(__arch64__)

// sparc64 SysV ELF. make_fcontext() builds the 176-byte frame of the trampoline at real
// (biased stack-pointer real - 2047) and below it the frame of the context-data at
// data = real - BOOST_CONTEXT_INLINE_FRAME_SIZE; the fcontext_t is data - 2047. The switch
// that resumes the new context releases the frame of the context-data in its delay slot, so
// the trampoline runs on its own frame and loads the context-function from real + 160.
__asm__(
    ".pushsection .text\n"
    ".globl boost_context_inline_trampoline\n"
    ".hidden boost_context_inline_trampoline\n"
    ".type boost_context_inline_trampoline, %function\n"
    ".p2align 4\n"
    "boost_context_inline_trampoline:\n"
    "    .cfi_startproc\n"
    "    .cfi_undefined 15\n"
    "    ldx [%sp + 2047 + 160], %o3\n"
    "    call boost_context_inline_entry\n"
    "    nop\n"
    // unimp: the integrated assembler of Clang 15-19 knows no illtrap (same encoding)
    "    unimp 0\n"
    "    .cfi_endproc\n"
    ".size boost_context_inline_trampoline,.-boost_context_inline_trampoline\n"
    ".popsection\n");

namespace boost {
namespace context {
namespace detail {

fcontext_t make_fcontext( void * sp, std::size_t /* size */, void (* fn)( transfer_t) )
{
    // shift address to the lower 16 byte boundary
    std::uintptr_t const top = reinterpret_cast< std::uintptr_t >( sp) & ~ static_cast< std::uintptr_t >( 15);
    // real address of the frame of the trampoline
    std::uintptr_t const real = top - 176;
    std::uintptr_t * const entry = reinterpret_cast< std::uintptr_t * >( real);
    // real address of the frame of the context-data, laid out as the asm statement in
    // inline_switch() expects it
    std::uintptr_t const data = real - BOOST_CONTEXT_INLINE_FRAME_SIZE;
    std::uintptr_t * const slots = reinterpret_cast< std::uintptr_t * >( data);

    slots[ 128 / sizeof( std::uintptr_t)] = 0; // fp
    slots[ 136 / sizeof( std::uintptr_t)] = 0; // i7
    slots[ 144 / sizeof( std::uintptr_t)] = reinterpret_cast< std::uintptr_t >( boost_context_inline_trampoline);
    entry[ 160 / sizeof( std::uintptr_t)] = reinterpret_cast< std::uintptr_t >( fn); // context-function

    // the biased stack-pointer of the frame of the context-data
    return reinterpret_cast< fcontext_t >( data - 2047);
}

}}}

#elif defined(__alpha__)

// alpha SysV ELF. The context-function is at E where the trampoline loads it. The
// trampoline computes the global pointer of this module from its own address, which the
// call of boost_context_inline_entry (!samegp) relies on; the context-data of a new
// context carries none.
__asm__(
    ".pushsection .text\n"
    ".globl boost_context_inline_trampoline\n"
    ".hidden boost_context_inline_trampoline\n"
    ".type boost_context_inline_trampoline, @function\n"
    ".ent boost_context_inline_trampoline\n"
    ".p2align 4\n"
    "boost_context_inline_trampoline:\n"
    "    .cfi_startproc\n"
    "    .cfi_undefined 26\n"
    "    .frame $30, 0, $26, 0\n"
    "    .prologue 0\n"
    "    br $29, 1f\n"
    "1:  ldgp $29, 0($29)\n"
    "    ldq $19, 0($30)\n"
    "    bsr $26, boost_context_inline_entry !samegp\n"
    "    halt\n"
    "    .cfi_endproc\n"
    "    .end boost_context_inline_trampoline\n"
    ".popsection\n");

namespace boost {
namespace context {
namespace detail {

fcontext_t make_fcontext( void * sp, std::size_t /* size */, void (* fn)( transfer_t) )
{
    // shift address to the lower 16 byte boundary
    std::uintptr_t const top = reinterpret_cast< std::uintptr_t >( sp) & ~ static_cast< std::uintptr_t >( 15);
    // stack-pointer of the new context when the trampoline is entered; the slot holds the
    // context-function
    std::uintptr_t const E = top - 16;
    std::uintptr_t * const entry = reinterpret_cast< std::uintptr_t * >( E);
    // context-data, laid out as the asm statement in inline_switch() expects it
    std::uintptr_t * const data = reinterpret_cast< std::uintptr_t * >(
            E - BOOST_CONTEXT_INLINE_FRAME_SIZE);

    // $15, $29 and the callee-saved registers start out zero
    for ( std::size_t i = 0; i < BOOST_CONTEXT_INLINE_FRAME_SIZE / sizeof( std::uintptr_t); ++i) {
        data[ i] = 0;
    }
    // resume address
    data[2] = reinterpret_cast< std::uintptr_t >( boost_context_inline_trampoline);
    // context-function
    entry[0] = reinterpret_cast< std::uintptr_t >( fn);

    return reinterpret_cast< fcontext_t >( data);
}

}}}

#elif defined(__loongarch64)

// loongarch64 SysV ELF. The context-function is at E where the trampoline loads it.
__asm__(
    ".pushsection .text\n"
    ".globl boost_context_inline_trampoline\n"
    ".hidden boost_context_inline_trampoline\n"
    ".type boost_context_inline_trampoline,@function\n"
    ".p2align 4\n"
    "boost_context_inline_trampoline:\n"
    "    .cfi_startproc\n"
    "    .cfi_undefined 1\n"
    "    ld.d $a3, $sp, 0\n"
    "    bl boost_context_inline_entry\n"
    "    break 0\n"
    "    .cfi_endproc\n"
    ".size boost_context_inline_trampoline,.-boost_context_inline_trampoline\n"
    ".popsection\n");

namespace boost {
namespace context {
namespace detail {

fcontext_t make_fcontext( void * sp, std::size_t /* size */, void (* fn)( transfer_t) )
{
    // shift address to the lower 16 byte boundary
    std::uintptr_t const top = reinterpret_cast< std::uintptr_t >( sp) & ~ static_cast< std::uintptr_t >( 15);
    // stack-pointer of the new context when the trampoline is entered; the slot holds the
    // context-function
    std::uintptr_t const E = top - 16;
    std::uintptr_t * const entry = reinterpret_cast< std::uintptr_t * >( E);
    // context-data, laid out as the asm statement in inline_switch() expects it
    std::uintptr_t * const data = reinterpret_cast< std::uintptr_t * >(
            E - BOOST_CONTEXT_INLINE_FRAME_SIZE);

    data[0] = 0;
    data[1] = reinterpret_cast< std::uintptr_t >( boost_context_inline_trampoline);
    // saved s8
    data[2] = 0;
    entry[0] = reinterpret_cast< std::uintptr_t >( fn);

    return reinterpret_cast< fcontext_t >( data);
}

}}}

#elif defined(__mips__)

// mips32 o32 and mips64 n64 ELF. The context-function is at E and the address of
// boost_context_inline_entry at E + sizeof(void*), where the trampoline loads them; on o32
// [E, E + 16) doubles as the argument save area of the helper's frame, the slots are read
// before the call. The trampoline does not use $28: boost_context_inline_entry derives its
// $28 from $25 with -mabicalls, and with -mno-abicalls $28 holds _gp in every context.
# if defined(_ABIO32) && ( _MIPS_SIM == _ABIO32)
#  define BOOST_CONTEXT_INLINE_LOAD "lw"
#  define BOOST_CONTEXT_INLINE_HELPER_SLOT "4"
# else
#  define BOOST_CONTEXT_INLINE_LOAD "ld"
#  define BOOST_CONTEXT_INLINE_HELPER_SLOT "8"
# endif
__asm__(
    ".pushsection .text\n"
    ".globl boost_context_inline_trampoline\n"
    ".hidden boost_context_inline_trampoline\n"
    ".type boost_context_inline_trampoline,@function\n"
    ".p2align 4\n"
    ".set push\n"
    ".set noreorder\n"
    ".set nomacro\n"
    "boost_context_inline_trampoline:\n"
    "    .cfi_startproc\n"
    "    .cfi_undefined 31\n"
    "    " BOOST_CONTEXT_INLINE_LOAD " $25, " BOOST_CONTEXT_INLINE_HELPER_SLOT "($29)\n"
    "    " BOOST_CONTEXT_INLINE_LOAD " $7, 0($29)\n"
    "    jalr  $25\n"
    "     nop\n"
    "    break\n"
    "    .cfi_endproc\n"
    ".set pop\n"
    ".size boost_context_inline_trampoline,.-boost_context_inline_trampoline\n"
    ".popsection\n");
# undef BOOST_CONTEXT_INLINE_LOAD
# undef BOOST_CONTEXT_INLINE_HELPER_SLOT

namespace boost {
namespace context {
namespace detail {

fcontext_t make_fcontext( void * sp, std::size_t /* size */, void (* fn)( transfer_t) )
{
    // shift address to the lower 16 byte boundary
    std::uintptr_t const top = reinterpret_cast< std::uintptr_t >( sp) & ~ static_cast< std::uintptr_t >( 15);
    // stack-pointer of the new context when the trampoline is entered; the slots hold the
    // context-function and the address of boost_context_inline_entry
    std::uintptr_t const E = top - 16;
    std::uintptr_t * const entry = reinterpret_cast< std::uintptr_t * >( E);
    // context-data, laid out as the asm statement in inline_switch() expects it
    std::uintptr_t * const data = reinterpret_cast< std::uintptr_t * >(
            E - BOOST_CONTEXT_INLINE_FRAME_SIZE);

    // global pointer of the creating context
    std::uintptr_t gp;
    __asm__ __volatile__( "move %0, $28" : "=r"( gp) );
    // null frame-pointer terminator
    data[0] = 0;
    data[1] = gp;
    // resume address: entered by jump_fcontext() and ontop_fcontext()
    data[2] = reinterpret_cast< std::uintptr_t >( boost_context_inline_trampoline);
    // saved $23
    data[3] = 0;
    // context-function and helper of the trampoline
    entry[0] = reinterpret_cast< std::uintptr_t >( fn);
    entry[1] = reinterpret_cast< std::uintptr_t >( & boost_context_inline_entry);

    return reinterpret_cast< fcontext_t >( data);
}

}}}

#elif defined(__aarch64__) && defined(__ELF__) && ! defined(__ILP32__)

// arm64 AAPCS ELF. The context-function is at E where the trampoline loads it.
#if defined(__ARM_FEATURE_BTI_DEFAULT) && ( __ARM_FEATURE_BTI_DEFAULT == 1)
# define BOOST_CONTEXT_INLINE_BTI "    hint #36\n"
#else
# define BOOST_CONTEXT_INLINE_BTI
#endif
__asm__(
    ".pushsection .text\n"
    ".globl boost_context_inline_trampoline\n"
    ".hidden boost_context_inline_trampoline\n"
    ".type boost_context_inline_trampoline,%function\n"
    ".p2align 4\n"
    "boost_context_inline_trampoline:\n"
    "    .cfi_startproc\n"
    "    .cfi_undefined 30\n"
    BOOST_CONTEXT_INLINE_BTI
    "    ldr x3, [sp]\n"
    "    bl boost_context_inline_entry\n"
    "    brk #0\n"
    "    .cfi_endproc\n"
    ".size boost_context_inline_trampoline,.-boost_context_inline_trampoline\n"
    ".popsection\n");
#undef BOOST_CONTEXT_INLINE_BTI

namespace boost {
namespace context {
namespace detail {

fcontext_t make_fcontext( void * sp, std::size_t /* size */, void (* fn)( transfer_t) )
{
    // shift address to the lower 16 byte boundary
    std::uintptr_t const top = reinterpret_cast< std::uintptr_t >( sp) & ~ static_cast< std::uintptr_t >( 15);
    // stack-pointer of the new context when the trampoline is entered; the slot holds the
    // context-function
    std::uintptr_t const E = top - 16;
    std::uintptr_t * const entry = reinterpret_cast< std::uintptr_t * >( E);
    // context-data, laid out as the asm statement in inline_switch() expects it
    std::uintptr_t * const data = reinterpret_cast< std::uintptr_t * >(
            E - BOOST_CONTEXT_INLINE_FRAME_SIZE);

    // null frame-pointer terminator
    data[0] = 0;
    // resume address: entered by jump_fcontext() and ontop_fcontext()
    data[1] = reinterpret_cast< std::uintptr_t >( boost_context_inline_trampoline);
    // saved x19
    data[2] = 0;
    // context-function
    entry[0] = reinterpret_cast< std::uintptr_t >( fn);

    return reinterpret_cast< fcontext_t >( data);
}

}}}

#elif defined(__arm__) && defined(__ELF__)

// arm AAPCS ELF. The context-function is at E where the trampoline loads it.
__asm__(
    ".pushsection .text\n"
    ".globl boost_context_inline_trampoline\n"
    ".hidden boost_context_inline_trampoline\n"
    ".type boost_context_inline_trampoline,%function\n"
#if defined(__thumb__)
    ".thumb\n"
    ".thumb_func\n"
#else
    ".arm\n"
#endif
    ".p2align 2\n"
    ".fnstart\n"
    "boost_context_inline_trampoline:\n"
    ".cantunwind\n"
    "    ldr r3, [sp]\n"
    "    bl boost_context_inline_entry\n"
    "    udf #0\n"
    ".fnend\n"
    ".size boost_context_inline_trampoline,.-boost_context_inline_trampoline\n"
    ".popsection\n");

namespace boost {
namespace context {
namespace detail {

fcontext_t make_fcontext( void * sp, std::size_t /* size */, void (* fn)( transfer_t) )
{
    // shift address to the lower 16 byte boundary
    std::uintptr_t const top = reinterpret_cast< std::uintptr_t >( sp) & ~ static_cast< std::uintptr_t >( 15);
    // stack-pointer of the new context when the trampoline is entered; the slot holds the
    // context-function
    std::uintptr_t const E = top - 16;
    std::uintptr_t * const entry = reinterpret_cast< std::uintptr_t * >( E);
    // context-data, laid out as the asm statement in inline_switch() expects it
    std::uintptr_t * const data = reinterpret_cast< std::uintptr_t * >(
            E - BOOST_CONTEXT_INLINE_FRAME_SIZE);

    // resume address: entered by jump_fcontext() and ontop_fcontext()
    data[0] = reinterpret_cast< std::uintptr_t >( boost_context_inline_trampoline);
#if defined(__thumb__)
    // Thumb-2 resume address
    data[0] |= 1u;
#endif
    // saved r6, r7, r9 and r11
    data[1] = 0;
    data[2] = 0;
    data[3] = 0;
    data[4] = 0;
    // lr slot (lr is clobbered by the switch)
    data[5] = 0;
    // context-function
    entry[0] = reinterpret_cast< std::uintptr_t >( fn);

    return reinterpret_cast< fcontext_t >( data);
}

}}}

#elif defined(__aarch64__) && defined(__APPLE__) && defined(__MACH__) && ! defined(__ILP32__)

// arm64 AAPCS Mach-O. The context-function is at E where the trampoline loads it.
__asm__(
    ".pushsection __TEXT,__text,regular,pure_instructions\n"
    ".globl _boost_context_inline_trampoline\n"
    ".private_extern _boost_context_inline_trampoline\n"
    ".p2align 2\n"
    "_boost_context_inline_trampoline:\n"
    "    .cfi_startproc\n"
    "    .cfi_undefined 30\n"
    "    ldr x3, [sp]\n"
    "    bl _boost_context_inline_entry\n"
    "    brk #0\n"
    "    .cfi_endproc\n"
    ".popsection\n");

namespace boost {
namespace context {
namespace detail {

fcontext_t make_fcontext( void * sp, std::size_t /* size */, void (* fn)( transfer_t) )
{
    // shift address to the lower 16 byte boundary
    std::uintptr_t const top = reinterpret_cast< std::uintptr_t >( sp) & ~ static_cast< std::uintptr_t >( 15);
    // stack-pointer of the new context when the trampoline is entered; the slot holds the
    // context-function
    std::uintptr_t const E = top - 16;
    std::uintptr_t * const entry = reinterpret_cast< std::uintptr_t * >( E);
    // context-data, laid out as the asm statement in inline_switch() expects it
    std::uintptr_t * const data = reinterpret_cast< std::uintptr_t * >(
            E - BOOST_CONTEXT_INLINE_FRAME_SIZE);

    // null frame-pointer terminator
    data[0] = 0;
    // resume address: entered by jump_fcontext() and ontop_fcontext()
    std::uintptr_t tramp = reinterpret_cast< std::uintptr_t >( boost_context_inline_trampoline);
#if defined(__arm64e__)
    // sign with the address of the resume-address slot, as the switch resumes
    std::uintptr_t * const slot = data + 1;
    __asm__("pacia %0, %1" : "+r"( tramp) : "r"( slot) );
#endif
    data[1] = tramp;
    // saved x19
    data[2] = 0;
    // context-function
    entry[0] = reinterpret_cast< std::uintptr_t >( fn);

    return reinterpret_cast< fcontext_t >( data);
}

}}}

#elif defined(_WIN32) && defined(__aarch64__) && ! defined(__ILP32__)

// arm64 AAPCS PE. The context-function is in x19, which the switch restores.
//
// The trampoline is the outermost frame: its return-address is null, and the stack-pointer
// is equal to StackBase once it is unwound. A null return-address alone does not stop the
// unwinder, an access violation in the context would hang the process.
__asm__(
    ".text\n"
    ".def boost_context_inline_trampoline; .scl 2; .type 32; .endef\n"
    ".globl boost_context_inline_trampoline\n"
    ".p2align 2\n"
    ".seh_proc boost_context_inline_trampoline\n"
    "boost_context_inline_trampoline:\n"
    "    mov x30, xzr\n"
    "    .seh_nop\n"
    "    stp x29, x30, [sp, #-16]!\n"
    "    .seh_save_fplr_x 16\n"
    "    mov x29, sp\n"
    "    .seh_set_fp\n"
    "    .seh_endprologue\n"
    "    mov x3, x19\n"
    "    bl boost_context_inline_entry\n"
    "    brk #0xf000\n"
    ".seh_endproc\n");

namespace boost {
namespace context {
namespace detail {

fcontext_t make_fcontext( void * sp, std::size_t size, void (* fn)( transfer_t) )
{
    // stack-pointer of the new context when the trampoline is entered: the lower 16 byte
    // boundary
    std::uintptr_t const E = reinterpret_cast< std::uintptr_t >( sp) & ~ static_cast< std::uintptr_t >( 15);
    // context-data, laid out as the asm statement in inline_switch() expects it
    std::uintptr_t * const data = reinterpret_cast< std::uintptr_t * >(
            E - BOOST_CONTEXT_INLINE_FRAME_SIZE);

    std::uintptr_t const stack_limit = reinterpret_cast< std::uintptr_t >( sp) - size;
    // null frame-pointer terminator
    data[0] = 0;
    // resume address: entered by jump_fcontext() and ontop_fcontext()
    data[1] = reinterpret_cast< std::uintptr_t >( boost_context_inline_trampoline);
    // TEB fields of the new context; StackBase is aligned like the stack-pointer
    data[2] = E;
    data[3] = stack_limit;
    data[4] = stack_limit;
    data[5] = 0;
    // saved x19: the context-function
    data[6] = reinterpret_cast< std::uintptr_t >( fn);

    return reinterpret_cast< fcontext_t >( data);
}

}}}

#else
# error "BOOST_USE_INLINE_ASM: unsupported architecture; use context-impl=fcontext"
#endif

#endif // BOOST_USE_INLINE_ASM
