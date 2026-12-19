
//          Copyright Oliver Kowalke 2026.
// Distributed under the Boost Software License, Version 1.0.
//    (See accompanying file LICENSE_1_0.txt or copy at
//          http://www.boost.org/LICENSE_1_0.txt)

// builds only for i386 SysV ELF, where the separately assembled context switch has a
// variant for a transfer_t returned in registers (BOOST_CONTEXT_I386_REG_STRUCT_RETURN)

#if ! ( defined(__i386__) && defined(__ELF__) && ( defined(__GNUC__) || defined(__clang__) ) )
# error "not i386 SysV ELF"
#endif
