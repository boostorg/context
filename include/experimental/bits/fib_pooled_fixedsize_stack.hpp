
//          Copyright Oliver Kowalke 2014.
// Distributed under the Boost Software License, Version 1.0.
//    (See accompanying file LICENSE_1_0.txt or copy at
//          http://www.boost.org/LICENSE_1_0.txt)

#ifndef BOOST_CONTEXT_POOLED_pooled_fixedsize_H
#define BOOST_CONTEXT_POOLED_pooled_fixedsize_H

#include <cassert>
#include <cstddef>
#include <cstdlib>
#include <memory>
#include <memory_resource>
#include <mutex>
#include <new>

#include <experimental/bits/fib_config.hpp>
#include <experimental/bits/fib_stack_context.hpp>
#include <experimental/bits/fib_stack_traits.hpp>

#if defined(BOOST_CONTEXT_USE_MAP_STACK)
extern "C" {
#include <sys/mman.h>
#include <stdlib.h>
}
#endif

#if defined(BOOST_USE_VALGRIND)
#include <valgrind/valgrind.h>
#endif

namespace std {
namespace experimental {

#if defined(BOOST_CONTEXT_USE_MAP_STACK)
namespace detail {
// the chunks of the pool are mapped with MAP_STACK
template< typename traitsT >
class map_stack_resource final : public std::pmr::memory_resource {
private:
    void * do_allocate( std::size_t bytes, std::size_t alignment) override {
        assert( alignment <= traitsT::page_size() );
        void * block;
        if ( ::posix_memalign( & block, traitsT::page_size(), bytes) != 0) {
            throw std::bad_alloc();
        }
        if ( ::mmap( block, bytes, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON | MAP_FIXED | MAP_STACK, -1, 0) == MAP_FAILED) {
            std::free( block);
            throw std::bad_alloc();
        }
        return block;
    }

    void do_deallocate( void * block, std::size_t, std::size_t) override {
        std::free( block);
    }

    bool do_is_equal( std::pmr::memory_resource const& other) const noexcept override {
        return this == & other;
    }
};
}
#endif

template< typename traitsT >
class basic_pooled_fixedsize_stack {
private:
    class storage {
    private:
        std::size_t                                 stack_size_;
#if defined(BOOST_CONTEXT_USE_MAP_STACK)
        detail::map_stack_resource< traitsT >       upstream_;
#endif
        // the copies of an allocator share the pool, and a context keeps a copy
        // and may end in another thread than the one that created it
        std::mutex                                  mtx_;
        std::pmr::unsynchronized_pool_resource      pool_;

    public:
        storage( std::size_t stack_size, std::size_t max_size) :
                stack_size_( stack_size),
#if defined(BOOST_CONTEXT_USE_MAP_STACK)
                pool_( std::pmr::pool_options{ max_size, stack_size }, & upstream_) {
#else
                pool_( std::pmr::pool_options{ max_size, stack_size }) {
#endif
            assert( traits_type::is_unbounded() || ( traits_type::maximum_size() >= stack_size_) );
        }

        stack_context allocate() {
            void * vp;
            {
                std::lock_guard< std::mutex > lk{ mtx_ };
                vp = pool_.allocate( stack_size_, alignof( std::max_align_t) );
            }
            stack_context sctx;
            sctx.size = stack_size_;
            sctx.sp = static_cast< char * >( vp) + sctx.size;
#if defined(BOOST_USE_VALGRIND)
            sctx.valgrind_stack_id = VALGRIND_STACK_REGISTER( sctx.sp, vp);
#endif
            return sctx;
        }

        void deallocate( stack_context & sctx) noexcept {
            assert( sctx.sp);
            assert( traits_type::is_unbounded() || ( traits_type::maximum_size() >= sctx.size) );

#if defined(BOOST_USE_VALGRIND)
            VALGRIND_STACK_DEREGISTER( sctx.valgrind_stack_id);
#endif
            void * vp = static_cast< char * >( sctx.sp) - sctx.size;
            std::lock_guard< std::mutex > lk{ mtx_ };
            pool_.deallocate( vp, stack_size_, alignof( std::max_align_t) );
        }
    };

    std::shared_ptr< storage >  storage_;

public:
    typedef traitsT traits_type;

    // max_size: the maximal number of stacks the pool requests from the system at once
    // (std::pmr::pool_options::max_blocks_per_chunk); zero leaves it to the library
    basic_pooled_fixedsize_stack( std::size_t stack_size = traits_type::default_size(),
                                  std::size_t max_size = 0) :
        storage_( std::make_shared< storage >( stack_size, max_size) ) {
    }

    stack_context allocate() {
        return storage_->allocate();
    }

    void deallocate( stack_context & sctx) noexcept {
        storage_->deallocate( sctx);
    }
};

typedef basic_pooled_fixedsize_stack< stack_traits >  pooled_fixedsize_stack;

}}

#endif // BOOST_CONTEXT_POOLED_pooled_fixedsize_H
