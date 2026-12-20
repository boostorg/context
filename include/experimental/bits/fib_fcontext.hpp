
//          Copyright Oliver Kowalke 2009.
// Distributed under the Boost Software License, Version 1.0.
//    (See accompanying file LICENSE_1_0.txt or copy at
//          http://www.boost.org/LICENSE_1_0.txt)

#ifndef BOOST_CONTEXT_DETAIL_FCONTEXT_H
#define BOOST_CONTEXT_DETAIL_FCONTEXT_H

#include <cstddef>

#include <experimental/bits/fib_config.hpp>

namespace std {
namespace experimental {
namespace detail {

typedef void*   fcontext_t;

struct transfer_t {
    fcontext_t  fctx;
    void    *   data;
};

}}}

// jump_fcontext() and ontop_fcontext() are inline functions (GNU inline assembly)
# include <experimental/bits/fib_fcontext_inline.hpp>

namespace std {
namespace experimental {
namespace detail {

BOOST_CONTEXT_DECL fcontext_t make_fcontext( void * sp, std::size_t size, void (* fn)( transfer_t) );

}}}

#endif // BOOST_CONTEXT_DETAIL_FCONTEXT_H

