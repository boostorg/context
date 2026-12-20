
//          Copyright Oliver Kowalke 2014.
// Distributed under the Boost Software License, Version 1.0.
//    (See accompanying file LICENSE_1_0.txt or copy at
//          http://www.boost.org/LICENSE_1_0.txt)

#if defined(BOOST_USE_SEGMENTED_STACKS)
# if ! defined(_WIN32)
#  include <experimental/bits/fib_posix_segmented_stack.hpp>
# endif
#endif
