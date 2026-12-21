
//          Copyright Oliver Kowalke 2026.
// Distributed under the Boost Software License, Version 1.0.
//    (See accompanying file LICENSE_1_0.txt or copy at
//          http://www.boost.org/LICENSE_1_0.txt)

// Check for LLVM libunwind as the unwinder of a program, linked: unw_getcontext() is a
// function of LLVM libunwind that the unwinder of libgcc does not have. The link succeeds if
// LLVM libunwind is among the libraries that a program is linked with: named by the driver
// (--unwindlib=libunwind), by the linker script libc++.so of a libc++ that was built for it,
// or on the command line. Its _Unwind functions are then the ones the program uses. A
// libunwind.so that is only a dependency of libc++abi.so does not make the link succeed;
// such a program uses the unwinder it is linked with.

extern "C" int unw_getcontext( void *);

int main( int argc, char * []) {
    // the probe is linked, not run; the condition keeps the call
    if ( argc > 100) {
        return unw_getcontext( nullptr);
    }
    return 0;
}
