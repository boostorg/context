
//          Copyright Oliver Kowalke 2026.
// Distributed under the Boost Software License, Version 1.0.
//    (See accompanying file LICENSE_1_0.txt or copy at
//          http://www.boost.org/LICENSE_1_0.txt)

// builds only where -fcf-protection=full enables the CET shadow stack code of fiber and
// continuation (x86 ELF, <cet.h>)

#if ! ( defined(__CET__) && ( __CET__ & 0x2) && defined(__unix__) )
# error "no CET shadow stack"
#endif

#include <cet.h>
#include <sys/mman.h>
#include <unistd.h>
