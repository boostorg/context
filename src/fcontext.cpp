// SPDX-FileCopyrightText: Copyright 2024 Arm Limited and/or its affiliates <open-source-office@arm.com>
// Distributed under the Boost Software License, Version 1.0.
//    (See accompanying file LICENSE_1_0.txt or copy at
//          http://www.boost.org/LICENSE_1_0.txt)

// This code wraps the plain C asm symbols into properly
// namespaced and mangled C++ symbols that are safe to
// export from a library.

#include <boost/context/detail/fcontext.hpp>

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

#else // BOOST_USE_INLINE_ASM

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
    // shift address to the lower 16 byte boundary
    std::uintptr_t const top = reinterpret_cast< std::uintptr_t >( sp) & ~ static_cast< std::uintptr_t >( 15);
    // stack-pointer of the new context when the trampoline is entered; the slot holds the
    // context-function
    std::uintptr_t * const entry = reinterpret_cast< std::uintptr_t * >( top - 0x10);
    // context-data, laid out as the asm statements in switch_fcontext() expect it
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

#endif // BOOST_USE_INLINE_ASM
