
//          Copyright Oliver Kowalke 2026.
// Distributed under the Boost Software License, Version 1.0.
//    (See accompanying file LICENSE_1_0.txt or copy at
//          http://www.boost.org/LICENSE_1_0.txt)

// The CET shadow stack code of fiber and continuation (-fcf-protection=full with
// SHADOW_STACK_SYSCALL) has to compile with assertions enabled. It is only compiled:
// running it needs a processor and a kernel with user shadow stacks.

#include <boost/context/continuation.hpp>
#include <boost/context/fiber.hpp>
#include <boost/context/fixedsize_stack.hpp>

namespace ctx = boost::context;

#if ! BOOST_CONTEXT_SHADOW_STACK
# error "BOOST_CONTEXT_SHADOW_STACK is not set"
#endif

int main() {
    ctx::fixedsize_stack salloc;
    ctx::fiber f{ std::allocator_arg, salloc, [](ctx::fiber && f) { return std::move( f); } };
    ctx::stack_context sctx = salloc.allocate();
    ctx::fiber g{ std::allocator_arg, ctx::preallocated( sctx.sp, sctx.size, sctx), salloc,
                  [](ctx::fiber && f) { return std::move( f); } };
    ctx::continuation c = ctx::callcc( std::allocator_arg, salloc,
                  [](ctx::continuation && c) { return std::move( c); } );
    ctx::stack_context sctx2 = salloc.allocate();
    ctx::continuation d = ctx::callcc( std::allocator_arg,
                  ctx::preallocated( sctx2.sp, sctx2.size, sctx2), salloc,
                  [](ctx::continuation && c) { return std::move( c); } );
    return 0;
}
