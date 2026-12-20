
//          Copyright Oliver Kowalke 2026.
// Distributed under the Boost Software License, Version 1.0.
//    (See accompanying file LICENSE_1_0.txt or copy at
//          http://www.boost.org/LICENSE_1_0.txt)

// Check for segmented stacks, compiled with -fsplit-stack and linked: the runtime library
// (libgcc) has to provide the split-stack functions that the segmented stacks of
// Boost.Context call. Compiling with -fsplit-stack alone is not enough: Clang accepts the
// option for targets whose libgcc has no split-stack support (loongarch64), and the tests
// fail to link there. For ppc64 and s390x Clang emits no split-stack prologue, which the
// #error in experimental/bits/fib_config.hpp rejects; mirrored here without including a
// Boost header.

#if defined(__clang__) && ! ( defined(__i386__) || defined(__x86_64__) )
# error "Clang supports segmented stacks only on x86"
#endif

#include <cstddef>

extern "C" {
void * __splitstack_makecontext( std::size_t, void **, std::size_t *);
void __splitstack_releasecontext( void **);
void __splitstack_resetcontext( void **);
void __splitstack_block_signals_context( void **, int *, int *);
void __splitstack_getcontext( void **);
void __splitstack_setcontext( void **);
}

int main( int argc, char * argv[]) {
    // the probe is linked, not run; the condition keeps the calls
    if ( argc > 100) {
        void * ctx[10] = {};
        std::size_t size = 0;
        __splitstack_getcontext( ctx);
        __splitstack_makecontext( 65536, ctx, & size);
        __splitstack_block_signals_context( ctx, nullptr, nullptr);
        __splitstack_resetcontext( ctx);
        __splitstack_setcontext( ctx);
        __splitstack_releasecontext( ctx);
        return argv[ 0][ 0];
    }
    return 0;
}
