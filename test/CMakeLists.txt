# Copyright Oliver Kowalke 2026.
# Distributed under the Boost Software License, Version 1.0.
# See accompanying file LICENSE_1_0.txt or copy at http://www.boost.org/LICENSE_1_0.txt

# Tests of the implementation that CMake has configured. Jamfile.v2 tests all implementations and
# more options, but on arm64 Windows b2 replaces fcontext_t by WinFiber: only this file tests the
# assembler sources there.
include(BoostTest OPTIONAL RESULT_VARIABLE HAVE_BOOST_TEST)

if(HAVE_BOOST_TEST)

set(BOOST_CONTEXT_TESTS test_apply test_callcc test_fiber test_invoke test_stack)

if(BOOST_CONTEXT_IMPLEMENTATION STREQUAL "fcontext" OR BOOST_CONTEXT_IMPLEMENTATION STREQUAL "inline-asm")
  list(APPEND BOOST_CONTEXT_TESTS test_fcontext test_fcontext_crash test_fcontext_regs test_fp_terminator)
endif()

if(BOOST_CONTEXT_IMPLEMENTATION STREQUAL "inline-asm")
  list(APPEND BOOST_CONTEXT_TESTS test_inline_asm)
endif()

foreach(BOOST_CONTEXT_TEST IN LISTS BOOST_CONTEXT_TESTS)
  boost_test(SOURCES ${BOOST_CONTEXT_TEST}.cpp
    LINK_LIBRARIES Boost::context Boost::array Boost::lexical_cast Boost::utility Boost::variant)
endforeach()

endif()
