fiber_context
=============

`std::experimental::fiber_context` of [P0876R24](https://wg21.link/p0876), "fiber_context - fibers
without scheduler": stackful context switching for C++23 with GCC and Clang.

A fiber is a flow of control with a stack of its own. A `fiber_context` represents a fiber that
is prepared or suspended; `std::move( f).resume()` suspends the running fiber and resumes `f`,
which receives a `fiber_context` that represents the suspended fiber. There is no scheduler: the
code decides which fiber runs next by resuming it.

```cpp
#include <experimental/fiber_context>
#include <iostream>

namespace ctx = std::experimental;

int main() {
    int value = 0;
    ctx::fiber_context generator{ [&value]( ctx::fiber_context && caller) {
        int a = 0, b = 1;
        for ( int i = 0; i < 10; ++i) {
            value = a;
            caller = std::move( caller).resume(); // suspends the generator
            int next = a + b;
            a = b;
            b = next;
        }
        return std::move( caller); // ends the generator, resumes main()
    } };
    while ( ( generator = std::move( generator).resume() ) ) {
        std::cout << value << ' ';
    }
    std::cout << '\n'; // 0 1 1 2 3 5 8 13 21 34
}
```

Features
--------

* The class of P0876R24, `[fiber.context.class]`: `resume()`, `resume_with()`, `can_resume()`,
  `empty()`, `swap()`, and constructors that take an entry function and optionally a stack
  (`std::span<std::byte>`) with a deleter.
* `unwind()`, an addition to P0876R24: ends a suspended or prepared fiber by unwinding its stack
  without an exception (`_Unwind_ForcedUnwind()`; GCC and Clang with libstdc++ or libc++abi on
  ELF).
* The context switch is GNU inline assembly at every place a fiber is resumed: the compiler saves
  only the registers that are live there. On x86_64 and i386 (ELF) the switch is a built-in
  function of the compiler where GCC or Clang has one. A generator delivers a value in about 13 to
  14 ns on an Intel Xeon E5-2620 v4 (`performance/fibonacci.cpp`).
* Every fiber has its own exception state (libstdc++, libc++abi) and, on x86, ppc32 and s390x,
  its own floating-point control settings.
* The default stack is a fixed-size stack of 128 KiB, or a segmented stack that grows on demand
  when built with `segmented-stacks=on` (`BOOST_USE_SEGMENTED_STACKS`).
* x86_64 (also x32), i386, arm, arm64, mips32, mips64, ppc32, ppc64, riscv64, s390x, sparc64,
  loongarch64 and alpha, on ELF, Mach-O, PE and XCOFF.

Requirements
------------

GCC 12 or Clang 17 or newer, C++23 (`-std=c++23`). No dependency besides the C++ standard
library.

Building
--------

CMake: `cmake -S . -B build && cmake --build build`, then link the target `Boost::context`.

b2 (in a Boost source tree, with this library in `libs/context`): `b2 toolset=gcc boost_context`;
the tests: `b2 toolset=gcc test//minimal test//fc`.

Documentation
-------------

The documentation is in `doc/` (QuickBook); `b2` in `doc/` generates HTML in `doc/html/`.

License
-------

Distributed under the Boost Software License, Version 1.0 (see `LICENSE_1_0.txt` or
http://www.boost.org/LICENSE_1_0.txt).
