
//          Copyright Oliver Kowalke 2026.
// Distributed under the Boost Software License, Version 1.0.
//    (See accompanying file LICENSE_1_0.txt or copy at
//          http://www.boost.org/LICENSE_1_0.txt)

// thread_local objects and the one change of threads that a fiber is allowed: a prepared
// fiber has no owning thread, and here the thread that resumes it first is not the thread
// that constructed it. Its entry function, and a function passed to resume_with(), then
// use the thread_local objects of the thread that resumed the fiber.
//
// On Linux the Jamfile compiles this file with -fPIC. Position-independent code gets the
// address of a thread_local object from a call (__tls_get_addr() or a TLS descriptor), and
// the compiler takes that address for a constant of the function: GCC 16 on x86_64 places
// one call per function, ahead of a switch if the registers are free there.

#include <thread>
#include <utility>

#include "check.hpp"

#include <experimental/fiber_context>

namespace ctx = std::experimental;

namespace {

thread_local int counter = 0;

// the entry function of a fiber that another thread resumes first
void test_entry_function() {
    int const before = counter;
    int * entry_counter = nullptr;
    ctx::fiber_context f{ [&entry_counter]( ctx::fiber_context && caller) {
        ++counter;
        entry_counter = & counter;
        return std::move( caller);
    }};
    bool object_of_thread = false;
    int thread_value = -1;
    std::thread{ [&] {
        f = std::move( f).resume();
        object_of_thread = ( entry_counter == & counter);
        thread_value = counter;
    }}.join();
    CHECK( f.empty() );
    CHECK( object_of_thread);
    CHECK_EQUAL( 1, thread_value);
    CHECK_EQUAL( before, counter);
}

// the function passed to resume_with() for a fiber that another thread resumes first
void test_resume_with() {
    int const before = counter;
    int * fn_counter = nullptr;
    ctx::fiber_context f{ []( ctx::fiber_context && caller) {
        return std::move( caller);
    }};
    bool object_of_thread = false;
    int thread_value = -1;
    std::thread{ [&] {
        f = std::move( f).resume_with( [&fn_counter]( ctx::fiber_context && caller) {
            ++counter;
            fn_counter = & counter;
            return std::move( caller);
        });
        object_of_thread = ( fn_counter == & counter);
        thread_value = counter;
    }}.join();
    CHECK( f.empty() );
    CHECK( object_of_thread);
    CHECK_EQUAL( 1, thread_value);
    CHECK_EQUAL( before, counter);
}

}

int main() {
    test_entry_function();
    test_resume_with();
    return test::report_errors();
}
