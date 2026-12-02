
//          Copyright Oliver Kowalke 2009.
// Distributed under the Boost Software License, Version 1.0.
//    (See accompanying file LICENSE_1_0.txt or copy at
//          http://www.boost.org/LICENSE_1_0.txt)

// ppc64 (ELFv2 little-endian and ELFv1 big-endian) context-switch register preservation regression tests.
//
// jump_fcontext/ontop_fcontext must preserve every non-volatile register of
// the SysV ABI: r14-r31, f14-f31 and v20-v31.  Older versions saved only the
// GPRs (and v31), so code in another context that used e.g. f14 or v20 --
// typically GCC auto-vectorised code -- corrupted the caller's registers.
//
// Why hand-written probes (test_probe_ppc64_regpreserve.S):
// a C++ function that names f14/v20 in an asm clobber list makes GCC save and
// restore those registers itself, so the test would pass regardless of
// jump_fcontext.  The probes load a sentinel straight into the register, call
// jump_fcontext and read the register back, with no compiler involvement.
//
// What each test detects:
//   fpr        f14 not saved/restored          (old asm: FAIL)
//   vmx        v20 not saved/restored          (old asm: FAIL)
//   vmx-align  VMX save area misaligned: stvx masks the effective address to
//              16 bytes, so a slot at offset 184 lands on 176 (the saved PC)
//              and the switch returns to garbage (crash)
//   entry-sp   a new context is entered with a 16-byte aligned SP and a
//              64-byte linkage area inside the stack allocation, back-chain 0
//   ontop      ontop_fcontext uses the same frame layout
//   ontop-first (ELFv1 only) ontop_fcontext on a never-entered context takes
//              the use_entry_arg path and must resume it via the saved PC

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <new>

#include <boost/core/lightweight_test.hpp>
#include <boost/context/detail/fcontext.hpp>

#if defined(__powerpc64__) && \
    ((defined(_CALL_ELF) && _CALL_ELF == 2) || defined(_CALL_LINUX))

#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#if defined(BOOST_CONTEXT_USE_MAP_STACK)
extern "C" {
#include <sys/mman.h>
}
#endif

namespace ctx = boost::context::detail;

// Implemented in test_probe_ppc64_regpreserve.S
extern "C" {
    // f14 = pi; jump_fcontext(fctx, 0); return f14
    double   probe_fpr_jump(ctx::fcontext_t fctx);
    // v20 = 0xDEADBEEFCAFEBABE; jump_fcontext(fctx, 0); return v20 (high dword)
    uint64_t probe_vmx_jump(ctx::fcontext_t fctx);
    // v31 = all ones (first VMX save slot); jump_fcontext(fctx, 0); return v31
    uint64_t probe_vmx_align_jump(ctx::fcontext_t fctx);
    // context entry function: zeroes f14, v20 and v31, then jumps back
    void     probe_clobber_ctx(ctx::transfer_t t);
    // context entry function: jumps back passing its own entry SP as data
    void     probe_entry_sp_ctx(ctx::transfer_t t);
}

static const double   FPR_SENTINEL = 3.14159265358979323846; // 0x400921FB54442D18
static const uint64_t VMX_SENTINEL = 0xDEADBEEFCAFEBABEULL;

static const std::size_t STACK_SIZE = 512 * 1024;

// Simple stack: top-of-stack pointer for make_fcontext().
struct test_stack {
    void * limit;
    void * top;

    test_stack() {
#if defined(BOOST_CONTEXT_USE_MAP_STACK)
        limit = ::mmap(0, STACK_SIZE, PROT_READ | PROT_WRITE,
                       MAP_PRIVATE | MAP_ANON | MAP_STACK, -1, 0);
        if (limit == MAP_FAILED) throw std::bad_alloc();
#else
        limit = std::malloc(STACK_SIZE);
        if (!limit) throw std::bad_alloc();
#endif
        top = static_cast<char *>(limit) + STACK_SIZE;
    }

    ~test_stack() {
#if defined(BOOST_CONTEXT_USE_MAP_STACK)
        ::munmap(limit, STACK_SIZE);
#else
        std::free(limit);
#endif
    }

    ctx::fcontext_t make(void (* fn)(ctx::transfer_t)) {
        ctx::fcontext_t f = ctx::make_fcontext(top, STACK_SIZE, fn);
        BOOST_TEST(f != nullptr);
        return f;
    }
};

// f14 must survive a switch to a context that clobbers it.
static void test_fpr_preserved() {
    test_stack st;
    double got = probe_fpr_jump(st.make(probe_clobber_ctx));
    std::printf("[fpr]        sentinel=%.17g got=%.17g  %s\n", FPR_SENTINEL, got,
                got == FPR_SENTINEL ? "PASS" : "FAIL *** f14 was clobbered");
    BOOST_TEST_EQ(got, FPR_SENTINEL);
}

// v20 must survive a switch to a context that clobbers it.
static void test_vmx_preserved() {
    test_stack st;
    uint64_t got = probe_vmx_jump(st.make(probe_clobber_ctx));
    std::printf("[vmx]        sentinel=0x%016llx got=0x%016llx  %s\n",
                (unsigned long long)VMX_SENTINEL, (unsigned long long)got,
                got == VMX_SENTINEL ? "PASS" : "FAIL *** v20 was clobbered");
    BOOST_TEST_EQ(got, VMX_SENTINEL);
}

// v31 is the first VMX save slot.  If that slot is not 16-byte aligned, stvx
// overwrites the saved PC with v31 (all ones) and the switch crashes.  A
// non-zero v31 is required: zero would be indistinguishable from an
// untouched slot.
static void test_vmx_alignment() {
    test_stack st;
    uint64_t got = probe_vmx_align_jump(st.make(probe_clobber_ctx));
    std::printf("[vmx-align]  v31=0x%016llx  %s\n", (unsigned long long)got,
                got == ~0ULL ? "PASS" : "FAIL *** v31 not preserved");
    BOOST_TEST_EQ(got, ~0ULL);
}

// make_fcontext/jump_fcontext must hand a new context an SP that is 16-byte
// aligned and leaves a linkage + parameter area (64 bytes) *inside* the stack
// allocation: the context function is entered as if called, so its prologue
// stores the LR at 16(r1) and its back-chain at 0(r1).  If the frame
// make_fcontext reserves equals the frame jump_fcontext pops, that area ends
// up above the top of the stack.  The back-chain word must also be zero.
static const std::size_t LINKAGE_AREA = 64;

static void test_entry_sp() {
    test_stack st;
    ctx::transfer_t t = ctx::jump_fcontext(st.make(probe_entry_sp_ctx), nullptr);
    uintptr_t sp  = (uintptr_t)t.data;
    uintptr_t top = (uintptr_t)st.top;
    std::size_t room = (sp <= top) ? (std::size_t)(top - sp) : 0;
    bool aligned = (sp % 16 == 0);
    bool inside  = (room >= LINKAGE_AREA);
    bool chain0  = inside && *(uint64_t *)sp == 0;

    std::printf("[entry-sp]   sp=0x%016llx top-sp=%llu aligned=%d backchain0=%d  %s\n",
                (unsigned long long)sp, (unsigned long long)room,
                (int)aligned, (int)chain0,
                (aligned && inside && chain0) ? "PASS"
                    : "FAIL *** SP misaligned or linkage area outside stack");
    BOOST_TEST(aligned);
    BOOST_TEST(inside);
    BOOST_TEST(chain0);
}

// ontop_fcontext: runs fn on the target context's stack and returns its
// result to the resumed context.
static int ontop_calls = 0;

static ctx::transfer_t ontop_fn(ctx::transfer_t t) {
    ++ontop_calls;
    return t;
}

static void ctx_fn_ontop(ctx::transfer_t t) {
    t = ctx::jump_fcontext(t.fctx, nullptr);
    ctx::jump_fcontext(t.fctx, (void *)42);
}

static void test_ontop() {
    test_stack st;
    ontop_calls = 0;
    ctx::transfer_t t = ctx::jump_fcontext(st.make(ctx_fn_ontop), nullptr);
    t = ctx::ontop_fcontext(t.fctx, nullptr, ontop_fn);
    std::printf("[ontop]      calls=%d data=%p  %s\n", ontop_calls, t.data,
                (ontop_calls == 1 && t.data == (void *)42) ? "PASS" : "FAIL");
    BOOST_TEST_EQ(1, ontop_calls);
    BOOST_TEST_EQ((void *)42, t.data);
}

#if !(defined(_CALL_ELF) && _CALL_ELF == 2)
// ELFv1 only: ontop_fcontext on a context that was never entered.
// make_fcontext leaves 0 in the "hidden" slot, so ontop_fcontext takes the
// use_entry_arg path: it calls fn, reloads CTR from the saved PC (176(r1)),
// and resumes the context's entry function with fn's result.  Reloading CTR
// from anywhere else (e.g. the fn descriptor) calls fn a second time and
// then runs the context's `finish` stub, which _exit(0)s -- silently, with a
// success status.  So the scenario runs in a child that must exit with a
// marker status, and the parent checks for it.
static const int FIRST_ENTRY_OK = 77;
static int   first_fn_calls    = 0;
static int   first_entry_calls = 0;
static void *first_entry_data  = nullptr;

static ctx::transfer_t first_ontop_fn(ctx::transfer_t t) {
    ++first_fn_calls;
    t.data = (void *)0x2a;
    return t;
}

static void first_entry_fn(ctx::transfer_t t) {
    ++first_entry_calls;
    first_entry_data = t.data;
    ctx::jump_fcontext(t.fctx, nullptr);
}

static void test_ontop_first_entry() {
    std::fflush(stdout);
    pid_t pid = ::fork();
    if (pid == 0) {
        test_stack st;
        ctx::fcontext_t f = ctx::make_fcontext(st.top, STACK_SIZE, first_entry_fn);
        ctx::ontop_fcontext(f, nullptr, first_ontop_fn);   // no jump_fcontext first
        bool ok = first_fn_calls == 1 && first_entry_calls == 1 &&
                  first_entry_data == (void *)0x2a;
        ::_exit(ok ? FIRST_ENTRY_OK : 1);
    }
    int status = 0;
    BOOST_TEST(pid > 0 && ::waitpid(pid, &status, 0) == pid);
    bool ok = WIFEXITED(status) && WEXITSTATUS(status) == FIRST_ENTRY_OK;
    std::printf("[ontop-first] child status=0x%x  %s\n", status,
                ok ? "PASS" : "FAIL *** ontop_fcontext on a new context did not resume it");
    BOOST_TEST(ok);
}
#endif

int main() {
    // Unbuffered so the output survives a crash (expected on broken asm).
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    test_fpr_preserved();
    test_vmx_preserved();
    test_vmx_alignment();
    test_entry_sp();
    test_ontop();
#if !(defined(_CALL_ELF) && _CALL_ELF == 2)
    test_ontop_first_entry();
#endif
    return boost::report_errors();
}

#else // not ppc64 SysV ELF

int main() {
    std::printf("ppc64 SysV ELF only -- skipped\n");
    return 0;
}

#endif
