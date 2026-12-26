
//          Copyright Oliver Kowalke 2026.
// Distributed under the Boost Software License, Version 1.0.
//    (See accompanying file LICENSE_1_0.txt or copy at
//          http://www.boost.org/LICENSE_1_0.txt)

#ifndef BOOST_CONTEXT_DETAIL_FCONTEXT_INLINE_H
#define BOOST_CONTEXT_DETAIL_FCONTEXT_INLINE_H

// jump_fcontext() and ontop_fcontext() as GNU inline assembly (SysV ELF, x86_64 x32 ELF,
// MIPS o32/n64 ELF, x86_64 SysV Mach-O, PowerPC SysV XCOFF/Mach-O, x86_64/i386 MS PE and
// ARM AAPCS ELF/Mach-O/PE). make_fcontext() stays in the library (src/fcontext.cpp) and
// shares the context-data layout defined by the architecture header.
//
// Each architecture supplies `inline_switch()` and the layout of the context-data in
// experimental/bits/fc_fcontext_<arch>_<abi>_<format>_inline.hpp.
//
// If the compiler has built-in functions for the switch, experimental/bits/fc_fcontext_builtin.hpp
// supplies inline_switch() and make_fcontext() instead (BOOST_CONTEXT_FIBER_BUILTINS).

// needs transfer_t, which fcontext.hpp defines before it includes this header
#if ! defined(BOOST_CONTEXT_DETAIL_FCONTEXT_H)
# error "include <experimental/bits/fc_fcontext.hpp> instead"
#endif

#if ! ( defined(__GNUC__) || defined(__clang__) )
# error "fcontext_t: requires GCC or Clang"
#endif

#if defined(BOOST_CONTEXT_FIBER_BUILTINS)
# include <experimental/bits/fc_fcontext_builtin.hpp>
#elif defined(__ELF__)
#if defined(__x86_64__) && ! defined(__ILP32__)
# include <experimental/bits/fc_fcontext_x86_64_sysv_elf_inline.hpp>
#elif defined(__x86_64__)
# include <experimental/bits/fc_fcontext_x86_64_x32_elf_inline.hpp>
#elif defined(__i386__)
# include <experimental/bits/fc_fcontext_i386_sysv_elf_inline.hpp>
#elif defined(__powerpc64__)
# include <experimental/bits/fc_fcontext_ppc64_sysv_elf_inline.hpp>
#elif defined(__powerpc__)
# include <experimental/bits/fc_fcontext_ppc32_sysv_elf_inline.hpp>
#elif defined(__riscv) && ( __riscv_xlen == 64)
# include <experimental/bits/fc_fcontext_riscv64_sysv_elf_inline.hpp>
#elif defined(__s390x__)
# include <experimental/bits/fc_fcontext_s390x_sysv_elf_inline.hpp>
#elif defined(__sparc__) && defined(__arch64__)
# include <experimental/bits/fc_fcontext_sparc64_sysv_elf_inline.hpp>
#elif defined(__alpha__)
# include <experimental/bits/fc_fcontext_alpha_sysv_elf_inline.hpp>
#elif defined(__loongarch64)
# include <experimental/bits/fc_fcontext_loongarch64_sysv_elf_inline.hpp>
#elif defined(__mips__) && defined(_ABIO32) && ( _MIPS_SIM == _ABIO32)
# include <experimental/bits/fc_fcontext_mips32_o32_elf_inline.hpp>
#elif defined(__mips__) && defined(_ABI64) && ( _MIPS_SIM == _ABI64)
# include <experimental/bits/fc_fcontext_mips64_n64_elf_inline.hpp>
#elif defined(__mips__)
# error "fcontext_t: on mips only the o32 and n64 ABIs are supported"
#elif defined(__aarch64__) && ! defined(__ILP32__)
# include <experimental/bits/fc_fcontext_arm64_aapcs_elf_inline.hpp>
#elif defined(__arm__)
# include <experimental/bits/fc_fcontext_arm_aapcs_elf_inline.hpp>
#else
# error "fcontext_t: unsupported architecture"
#endif
#elif defined(__APPLE__) && defined(__MACH__) && defined(__aarch64__) && ! defined(__ILP32__)
# include <experimental/bits/fc_fcontext_arm64_aapcs_macho_inline.hpp>
#elif defined(__APPLE__) && defined(__MACH__) && defined(__x86_64__) && ! defined(__ILP32__)
# include <experimental/bits/fc_fcontext_x86_64_sysv_macho_inline.hpp>
#elif defined(__APPLE__) && defined(__MACH__) && defined(__ppc64__)
# include <experimental/bits/fc_fcontext_ppc64_sysv_macho_inline.hpp>
#elif defined(__APPLE__) && defined(__MACH__) && defined(__ppc__)
# include <experimental/bits/fc_fcontext_ppc32_sysv_macho_inline.hpp>
#elif defined(_AIX) && defined(__powerpc64__)
# include <experimental/bits/fc_fcontext_ppc64_sysv_xcoff_inline.hpp>
#elif defined(_AIX)
# include <experimental/bits/fc_fcontext_ppc32_sysv_xcoff_inline.hpp>
#elif defined(_WIN32) && defined(__aarch64__) && ! defined(__ILP32__)
# include <experimental/bits/fc_fcontext_arm64_aapcs_pe_inline.hpp>
#elif ( defined(_WIN32) || defined(__CYGWIN__) ) && defined(__x86_64__) && ! defined(__ILP32__)
# include <experimental/bits/fc_fcontext_x86_64_ms_pe_inline.hpp>
#elif defined(_WIN32) && defined(__i386__)
# include <experimental/bits/fc_fcontext_i386_ms_pe_inline.hpp>
#else
# error "fcontext_t: unsupported platform"
#endif

namespace std {
namespace experimental {
namespace detail {

// Suspends the current context, resumes `to` and returns the transfer_t the context that
// resumes the current context passes. `fn` is run on top of `to`.
BOOST_CONTEXT_FIBER_ABI [[gnu::always_inline]] inline
transfer_t switch_fcontext( fcontext_t const to, void * vp, transfer_t (* fn)( transfer_t) ) {
    void * const fctx = inline_switch( to, vp, fn);
    transfer_t t = { fctx, vp };
    // resumed by ontop_fcontext()
    if ( nullptr != fn) [[unlikely]] {
        t = fn( t);
    }
    return t;
}

BOOST_CONTEXT_FIBER_ABI [[gnu::always_inline]] inline
transfer_t jump_fcontext( fcontext_t const to, void * vp) {
    return switch_fcontext( to, vp, nullptr);
}

// based on an idea of Giovanni Derreta
BOOST_CONTEXT_FIBER_ABI [[gnu::always_inline]] inline
transfer_t ontop_fcontext( fcontext_t const to, void * vp, transfer_t (* fn)( transfer_t) ) {
    return switch_fcontext( to, vp, fn);
}

}}}

#endif // BOOST_CONTEXT_DETAIL_FCONTEXT_INLINE_H
