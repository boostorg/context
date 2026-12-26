
//          Copyright Oliver Kowalke 2017.
// Distributed under the Boost Software License, Version 1.0.
//    (See accompanying file LICENSE_1_0.txt or copy at
//          http://www.boost.org/LICENSE_1_0.txt)

#ifndef BOOST_CONTEXT_DETAIL_EXCEPTION_STATE_H
#define BOOST_CONTEXT_DETAIL_EXCEPTION_STATE_H

#include <experimental/bits/fc_config.hpp>

// libstdc++ and libc++abi (also libcxxrt) keep the exception state of a thread in
// __cxa_eh_globals; not with the Microsoft C++ ABI. These are the C++ libraries for which
// fc_config.hpp includes <cxxabi.h>.
#if defined(BOOST_CONTEXT_HAS_CXXABI_H)
# define BOOST_CONTEXT_MANAGE_EXCEPTION_STATE
#endif

// the ARM EHABI runtimes also keep the exceptions whose cleanups are running
#if defined(__arm__) && defined(__ARM_EABI__) && ! defined(__USING_SJLJ_EXCEPTIONS__) && \
    ! defined(__ARM_DWARF_EH__) && ! defined(__APPLE__)
# define BOOST_CONTEXT_EH_GLOBALS_PROPAGATING
#endif

#if ! defined(BOOST_CONTEXT_MANAGE_EXCEPTION_STATE)
namespace std {
namespace experimental {
namespace detail {

// manage_exception_state is a dummy struct unless we have specific support
struct manage_exception_state {
    // `owner`: the owning thread of the fiber that is resumed, nullptr for a prepared fiber
    explicit manage_exception_state( void const * owner) noexcept :
        thread_{ nullptr != owner ? owner : this_thread() } {
    }

    // identifies the calling thread: the address of an object every thread has one of
    static void const * this_thread() noexcept {
        static thread_local char tag;
        return & tag;
    }

    // the thread the object was constructed in
    void const * thread() const noexcept {
        return thread_;
    }

private:
    void const *    thread_;
};

} // namespace detail
} // namespace experimental
} // namespace std

#else // libstdc++, libc++abi
#include <cxxabi.h>

namespace __cxxabiv1 {
struct __cxa_eh_globals {
    void *       caughtExceptions;
    unsigned int uncaughtExceptions;
#if defined(BOOST_CONTEXT_EH_GLOBALS_PROPAGATING)
    void *       propagatingExceptions;
#endif
};

#if defined(_LIBCPP_VERSION)
// libc++abi and libcxxrt export the function, but <cxxabi.h> of libc++abi does not declare it
extern "C" __cxa_eh_globals * __cxa_get_globals();
#endif

// Gives every fiber an exception state of its own. The constructor runs before
// the switch: it saves the state of the fiber that is suspended and leaves an
// empty state to the fiber that is resumed. So when the suspended fiber is
// resumed, or unwound by an exception that a function executed on top of it
// throws (resume_with()), the state holds only what happened since; the
// destructor adds the saved state to it. While the state is empty, both only
// test it.
class manage_exception_state {
public:
    // `owner`: the owning thread of the fiber that is resumed, see thread(); nullptr for a
    // prepared fiber. Only its owning thread resumes a fiber, so for a suspended fiber this is
    // the address of the exception state of the calling thread, and the C++ runtime does not
    // have to be asked for it on every switch.
    explicit manage_exception_state( void const * owner) noexcept {
        if ( nullptr != owner) [[likely]] {
            globals_ = static_cast< __cxa_eh_globals * >( const_cast< void * >( owner) );
        } else {
            globals_ = eh_globals();
        }
        exception_state_ = * globals_;
        if ( ! empty() ) [[unlikely]] {
            globals_->caughtExceptions = nullptr;
            globals_->uncaughtExceptions = 0;
#if defined(BOOST_CONTEXT_EH_GLOBALS_PROPAGATING)
            globals_->propagatingExceptions = nullptr;
#endif
        }
    }

    ~manage_exception_state() {
        if ( ! empty() ) [[unlikely]] {
            __cxa_eh_globals * globals = eh_globals();
            globals->caughtExceptions = exception_state_.caughtExceptions;
            globals->uncaughtExceptions += exception_state_.uncaughtExceptions;
#if defined(BOOST_CONTEXT_EH_GLOBALS_PROPAGATING)
            // While an exception unwinds this fiber its own cleanup is on the list
            // and can not be linked to the saved ones from here; a fiber that was
            // suspended in a cleanup and is unwound keeps the current list.
            if ( nullptr == globals->propagatingExceptions) {
                globals->propagatingExceptions = exception_state_.propagatingExceptions;
            }
#endif
        }
    }

    // identifies the calling thread: every thread has __cxa_eh_globals of its own
    static void const * this_thread() noexcept {
        return eh_globals();
    }

    // the thread the object was constructed in
    void const * thread() const noexcept {
        return globals_;
    }

    // What the handler that the running fiber executes caught, as the C++ runtime keeps it:
    // the address at which the header of a C++ exception would begin in front of the
    // exception object. nullptr outside of a handler.
    static void const * caught() noexcept {
        return eh_globals()->caughtExceptions;
    }

    // The handler that the running fiber executed caught an object that is not a C++
    // exception, and it has ended: nothing is caught any more. This is what
    // __cxa_end_catch() does for such an object: libstdc++ before it calls the cleanup
    // function of the object, libc++abi after the call.
    static void end_catch() noexcept {
        eh_globals()->caughtExceptions = nullptr;
    }

    // Empties the exception state of the running fiber, which is not resumed again: what it
    // caught and rethrew while unwind() unwound its stack is not passed on to the fiber
    // that is resumed next.
    static void discard() noexcept {
        __cxa_eh_globals * const globals = eh_globals();
        globals->caughtExceptions = nullptr;
        globals->uncaughtExceptions = 0;
#if defined(BOOST_CONTEXT_EH_GLOBALS_PROPAGATING)
        globals->propagatingExceptions = nullptr;
#endif
    }

private:
    __cxa_eh_globals *  globals_;
    __cxa_eh_globals    exception_state_;

#if defined(__i386__) && defined(__ELF__)
    // what eh_globals() returned in this thread, nullptr before its first call
    [[gnu::visibility( "hidden")]] static inline constinit thread_local __cxa_eh_globals * cached_{ nullptr };
#endif

    bool empty() const noexcept {
        return nullptr == exception_state_.caughtExceptions &&
#if defined(BOOST_CONTEXT_EH_GLOBALS_PROPAGATING)
               nullptr == exception_state_.propagatingExceptions &&
#endif
               0 == exception_state_.uncaughtExceptions;
    }

    // The exception state of the calling thread. The compiler may use the address again after a
    // switch: a function goes on in the thread that called it. Only fiber_context_entry() can
    // change its thread, and must not call this.
    static __cxa_eh_globals * eh_globals() noexcept {
        // Shared libraries that each contain a C++ runtime can use copies of the inline
        // functions of this header from each other. All of them call the function of the same
        // runtime, because they share this pointer, too. With a direct call it would depend on
        // what the compiler inlines, and can_resume() could return false for a fiber of the
        // calling thread. (libc++abi does not declare the function noexcept.)
        static __cxa_eh_globals * ( * const volatile get)() = & __cxa_get_globals;
#if defined(__i386__) && defined(__ELF__)
        // One call takes several times as long as a switch (about 80 ns with glibc 2.44 on a
        // Broadwell Xeon): the C++ runtime gets the address of its thread_local object from
        // ___tls_get_addr(), which saves and restores all vector registers on i386.
        if ( nullptr == cached_) [[unlikely]] {
            cached_ = get();
        }
        return cached_;
#else
        return get();
#endif
    }
};
} // namespace __cxxabiv1

namespace std {
namespace experimental {
namespace detail {

using __cxxabiv1::manage_exception_state;

} // namespace detail
} // namespace experimental
} // namespace std
#endif // BOOST_CONTEXT_MANAGE_EXCEPTION_STATE

#endif // BOOST_CONTEXT_DETAIL_EXCEPTION_STATE_H
