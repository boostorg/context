
//          Copyright Oliver Kowalke 2016.
// Distributed under the Boost Software License, Version 1.0.
//    (See accompanying file LICENSE_1_0.txt or copy at
//          http://www.boost.org/LICENSE_1_0.txt)

#include <cstdlib>
#include <iostream>
#include <stdexcept>
#include <utility>

#include <experimental/fiber_context>

namespace ctx = std::experimental;

// a thrown object must be copyable, so the exception does not hold a fiber_context
struct my_exception : public std::runtime_error {
    using std::runtime_error::runtime_error;
};

int main() {
    // the fiber that throws in f waits here
    ctx::fiber_context back;
    ctx::fiber_context f{[&back](ctx::fiber_context && f) ->ctx::fiber_context {
        std::cout << "entered" << std::endl;
        try {
            f = std::move( f).resume();
        } catch ( my_exception & ex) {
            std::cerr << "my_exception: " << ex.what() << std::endl;
            return std::move( back);
        }
        return std::move( f);
    }};
    f = std::move( f).resume();
    f = std::move( f).resume_with([&back](ctx::fiber_context && f) ->ctx::fiber_context {
        back = std::move( f);
        throw my_exception("abc");
    });

    std::cout << "main: done" << std::endl;

    return EXIT_SUCCESS;
}
