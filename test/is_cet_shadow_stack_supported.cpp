
//          Copyright Oliver Kowalke 2026.
// Distributed under the Boost Software License, Version 1.0.
//    (See accompanying file LICENSE_1_0.txt or copy at
//          http://www.boost.org/LICENSE_1_0.txt)

// builds only where test_shadow_stack can run: -fcf-protection=full enables the CET shadow
// stack code of fiber and continuation (x86, <cet.h>) and map_shadow_stack is a Linux system
// call. The test also replaces syscall() and reaches the real one through dlsym(RTLD_NEXT);
// Cygwin defines __unix__ but has neither syscall() nor RTLD_NEXT.

#if ! ( defined(__CET__) && ( __CET__ & 0x2) && defined(__linux__) )
# error "no CET shadow stack"
#endif

#include <cet.h>
#include <sys/mman.h>
#include <unistd.h>
