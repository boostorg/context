
//          Copyright Oliver Kowalke 2026.
// Distributed under the Boost Software License, Version 1.0.
//    (See accompanying file LICENSE_1_0.txt or copy at
//          http://www.boost.org/LICENSE_1_0.txt)

#ifndef BOOST_CONTEXT_DETAIL_FCONTEXT_INLINE_H
#define BOOST_CONTEXT_DETAIL_FCONTEXT_INLINE_H

// jump_fcontext() and ontop_fcontext() as GNU inline assembly (SysV ELF, x86_64 x32 ELF,
// MIPS o32/n64 ELF, x86_64 SysV Mach-O, PowerPC SysV XCOFF/Mach-O, x86_64/i386 MS PE and
// ARM AAPCS ELF/Mach-O/PE). Selected with BOOST_USE_INLINE_ASM (b2:
// context-impl=inline-asm, CMake: BOOST_CONTEXT_IMPLEMENTATION=inline-asm); make_fcontext()
// stays in the library (src/fcontext.cpp) and shares the context-data layout defined by the
// architecture header.
//
// Each architecture supplies `inline_switch()` and the layout of the context-data in
// boost/context/detail/fcontext_<arch>_<abi>_<format>_inline.hpp.

// needs transfer_t, which fcontext.hpp defines before it includes this header
#if ! defined(BOOST_CONTEXT_DETAIL_FCONTEXT_H)
# error "include <boost/context/detail/fcontext.hpp> instead"
#endif

#if ! ( defined(__GNUC__) || defined(__clang__) )
# error "BOOST_USE_INLINE_ASM: requires GCC or Clang"
#endif

#if defined(__ELF__)
#if defined(__x86_64__) && ! defined(__ILP32__)
# include <boost/context/detail/fcontext_x86_64_sysv_elf_inline.hpp>
#elif defined(__x86_64__)
# include <boost/context/detail/fcontext_x86_64_x32_elf_inline.hpp>
#elif defined(__i386__)
# include <boost/context/detail/fcontext_i386_sysv_elf_inline.hpp>
#elif defined(__powerpc64__)
# include <boost/context/detail/fcontext_ppc64_sysv_elf_inline.hpp>
#elif defined(__powerpc__)
# include <boost/context/detail/fcontext_ppc32_sysv_elf_inline.hpp>
#elif defined(__riscv) && ( __riscv_xlen == 64)
# include <boost/context/detail/fcontext_riscv64_sysv_elf_inline.hpp>
#elif defined(__s390x__)
# include <boost/context/detail/fcontext_s390x_sysv_elf_inline.hpp>
#elif defined(__sparc__) && defined(__arch64__)
# include <boost/context/detail/fcontext_sparc64_sysv_elf_inline.hpp>
#elif defined(__alpha__)
# include <boost/context/detail/fcontext_alpha_sysv_elf_inline.hpp>
#elif defined(__loongarch64)
# include <boost/context/detail/fcontext_loongarch64_sysv_elf_inline.hpp>
#elif defined(__mips__) && defined(_ABIO32) && ( _MIPS_SIM == _ABIO32)
# include <boost/context/detail/fcontext_mips32_o32_elf_inline.hpp>
#elif defined(__mips__) && defined(_ABI64) && ( _MIPS_SIM == _ABI64)
# include <boost/context/detail/fcontext_mips64_n64_elf_inline.hpp>
#elif defined(__mips__)
# error "BOOST_USE_INLINE_ASM: on mips only the o32 and n64 ABIs are supported"
#elif defined(__aarch64__) && ! defined(__ILP32__)
# include <boost/context/detail/fcontext_arm64_aapcs_elf_inline.hpp>
#elif defined(__arm__)
# include <boost/context/detail/fcontext_arm_aapcs_elf_inline.hpp>
#else
# error "BOOST_USE_INLINE_ASM: unsupported architecture; use context-impl=fcontext"
#endif
#elif defined(__APPLE__) && defined(__MACH__) && defined(__aarch64__) && ! defined(__ILP32__)
# include <boost/context/detail/fcontext_arm64_aapcs_macho_inline.hpp>
#elif defined(__APPLE__) && defined(__MACH__) && defined(__x86_64__) && ! defined(__ILP32__)
# include <boost/context/detail/fcontext_x86_64_sysv_macho_inline.hpp>
#elif defined(__APPLE__) && defined(__MACH__) && defined(__ppc64__)
# include <boost/context/detail/fcontext_ppc64_sysv_macho_inline.hpp>
#elif defined(__APPLE__) && defined(__MACH__) && defined(__ppc__)
# include <boost/context/detail/fcontext_ppc32_sysv_macho_inline.hpp>
#elif defined(_AIX) && defined(__powerpc64__)
# include <boost/context/detail/fcontext_ppc64_sysv_xcoff_inline.hpp>
#elif defined(_AIX)
# include <boost/context/detail/fcontext_ppc32_sysv_xcoff_inline.hpp>
#elif defined(_WIN32) && defined(__aarch64__) && ! defined(__ILP32__)
# include <boost/context/detail/fcontext_arm64_aapcs_pe_inline.hpp>
#elif ( defined(_WIN32) || defined(__CYGWIN__) ) && defined(__x86_64__) && ! defined(__ILP32__)
# include <boost/context/detail/fcontext_x86_64_ms_pe_inline.hpp>
#elif defined(_WIN32) && defined(__i386__)
# include <boost/context/detail/fcontext_i386_ms_pe_inline.hpp>
#else
# error "BOOST_USE_INLINE_ASM: unsupported platform; use context-impl=fcontext"
#endif

namespace boost {
namespace context {
namespace detail {

// Suspends the current context, resumes `to` and returns the transfer_t the context that
// resumes the current context passes. `fn` is run on top of `to`.
BOOST_FORCEINLINE
transfer_t switch_fcontext( fcontext_t const to, void * vp, transfer_t (* fn)( transfer_t) ) {
    void * const fctx = inline_switch( to, vp, fn);
    transfer_t t = { fctx, vp };
    // resumed by ontop_fcontext()
    if ( BOOST_UNLIKELY( nullptr != fn) ) {
        t = fn( t);
    }
    return t;
}

BOOST_FORCEINLINE
transfer_t jump_fcontext( fcontext_t const to, void * vp) {
    return switch_fcontext( to, vp, nullptr);
}

// based on an idea of Giovanni Derreta
BOOST_FORCEINLINE
transfer_t ontop_fcontext( fcontext_t const to, void * vp, transfer_t (* fn)( transfer_t) ) {
    return switch_fcontext( to, vp, fn);
}

}}}

#endif // BOOST_CONTEXT_DETAIL_FCONTEXT_INLINE_H
