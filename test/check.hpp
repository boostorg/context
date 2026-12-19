
//          Copyright Oliver Kowalke 2026.
// Distributed under the Boost Software License, Version 1.0.
//    (See accompanying file LICENSE_1_0.txt or copy at
//          http://www.boost.org/LICENSE_1_0.txt)

// Checks of the tests: CHECK( expr), CHECK_EQUAL( a, b) and CHECK_GE( a, b) print a
// failed check with its location and count it; test::report_errors() prints the number
// of failed checks and returns the exit status of the test.

#ifndef BOOST_CONTEXT_TEST_CHECK_H
#define BOOST_CONTEXT_TEST_CHECK_H

#include <atomic>
#include <cstddef>
#include <iostream>
#include <source_location>
#include <type_traits>

namespace test {

inline std::atomic< int > errors{ 0 };

template< typename T >
void print( std::ostream & os, T const& v) {
    if constexpr ( std::is_same_v< T, std::nullptr_t >) {
        os << "nullptr";
    } else if constexpr ( std::is_pointer_v< T > && std::is_object_v< std::remove_pointer_t< T > > &&
                          ! std::is_volatile_v< std::remove_pointer_t< T > >) {
        // char pointers as addresses, not as strings
        os << static_cast< void const * >( v);
    } else if constexpr ( std::is_same_v< T, signed char > || std::is_same_v< T, unsigned char >) {
        os << static_cast< int >( v);
    } else {
        os << v;
    }
}

inline void failed( std::source_location const& loc) {
    std::cerr << "') failed in function '" << loc.function_name() << "'" << std::endl;
    ++errors;
}

inline void check( bool ok, char const * expr,
                   std::source_location const& loc = std::source_location::current() ) {
    if ( ! ok) {
        std::cerr << loc.file_name() << "(" << loc.line() << "): test '" << expr
                  << "' failed in function '" << loc.function_name() << "'" << std::endl;
        ++errors;
    }
}

// the operands may differ in signedness, as with the comparison operators
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wsign-compare"

template< typename T, typename U >
void check_eq( T const& t, U const& u, char const * expr1, char const * expr2,
               std::source_location const& loc = std::source_location::current() ) {
    if ( ! ( t == u) ) {
        std::cerr << loc.file_name() << "(" << loc.line() << "): test '" << expr1 << " == "
                  << expr2 << "' ('";
        print( std::cerr, t);
        std::cerr << "' != '";
        print( std::cerr, u);
        failed( loc);
    }
}

template< typename T, typename U >
void check_ge( T const& t, U const& u, char const * expr1, char const * expr2,
               std::source_location const& loc = std::source_location::current() ) {
    if ( ! ( t >= u) ) {
        std::cerr << loc.file_name() << "(" << loc.line() << "): test '" << expr1 << " >= "
                  << expr2 << "' ('";
        print( std::cerr, t);
        std::cerr << "' < '";
        print( std::cerr, u);
        failed( loc);
    }
}

#pragma GCC diagnostic pop

inline int report_errors() {
    int const n = errors.load();
    if ( 0 == n) {
        std::cerr << "No errors detected." << std::endl;
        return 0;
    }
    std::cerr << n << " error" << ( 1 == n ? "" : "s") << " detected." << std::endl;
    return 1;
}

}

#define CHECK( expr) ::test::check( static_cast< bool >( expr), #expr)
#define CHECK_EQUAL( a, b) ::test::check_eq( ( a), ( b), #a, #b)
#define CHECK_GE( a, b) ::test::check_ge( ( a), ( b), #a, #b)

#endif // BOOST_CONTEXT_TEST_CHECK_H
