/*
            Copyright Oliver Kowalke 2009.
   Distributed under the Boost Software License, Version 1.0.
      (See accompanying file LICENSE_1_0.txt or copy at
          http://www.boost.org/LICENSE_1_0.txt)

   ppc64 SysV ELF register-preservation probe for jump_fcontext
   (ELFv2 little-endian first, ELFv1 big-endian at the end of the file).

   These functions are non-leaf (they call jump_fcontext via bl) so they
   MUST set up a proper stack frame and save LR — otherwise jump_fcontext
   captures the wrong return address as the resume PC and the test hangs.

   Critically, the frame saves only what the ABI requires (LR, back-chain).
   It deliberately does NOT save f14 or v20, so those registers cross the
   jump_fcontext call with zero compiler interference.  jump_fcontext is the
   only thing responsible for preserving them across the switch.

   Frame layout (both probes, 64 bytes):
     r1+0   : back-chain (old r1)
     r1+16  : saved LR  (ABI: LR save word is at caller_sp+16)
     r1+32  : padding to 64-byte frame (must be 16-byte aligned)
   Total: 64 bytes (minimum ABI frame for a function with a bl).
*/

#if _CALL_ELF == 2

.file "test_probe_ppc64_regpreserve.S"
.text
.align 2

/* ── probe_fpr_jump ──────────────────────────────────────────────────────── */
/* double probe_fpr_jump(fcontext_t fctx)
   r3 = fctx passed straight through as first arg to jump_fcontext.
   Loads pi (0x400921FB54442D18) into f14, calls jump_fcontext(fctx, 0),
   then returns f14 in f1.  The frame saves LR but NOT f14.
*/
.globl probe_fpr_jump
.type  probe_fpr_jump, @function
probe_fpr_jump:
    .localentry probe_fpr_jump, 0

    /* Standard non-leaf prologue: save LR, allocate frame. */
    mflr  %r0
    std   %r0, 16(%r1)          /* save LR at caller_sp+16 */
    stdu  %r1, -64(%r1)         /* allocate 64-byte frame, store back-chain */

    /* Build pi bit pattern (0x400921FB54442D18) in r5:r6, store to frame,
       load into f14 via lfd.  We use the frame scratch area (r1+32). */
    lis   %r5, 0x4009
    ori   %r5, %r5, 0x21FB
    sldi  %r5, %r5, 32
    lis   %r6, 0x5444
    ori   %r6, %r6, 0x2D18
    or    %r5, %r5, %r6
    std   %r5, 32(%r1)
    lfd   %f14, 32(%r1)         /* f14 = pi — NOT saved in prologue */

    /* Call jump_fcontext(fctx, NULL):  r3=fctx (already set), r4=0. */
    li    %r4, 0
    bl    jump_fcontext
    nop

    /* Epilogue: restore LR, deallocate frame, return f14 in f1. */
    addi  %r1, %r1, 64
    ld    %r0, 16(%r1)
    mtlr  %r0
    fmr   %f1, %f14
    blr

    .size probe_fpr_jump, .-probe_fpr_jump


/* ── probe_vmx_jump ──────────────────────────────────────────────────────── */
/* uint64_t probe_vmx_jump(fcontext_t fctx)
   Loads 0xDEADBEEFCAFEBABE into v20 (VS52), calls jump_fcontext(fctx, 0),
   returns low 64 bits of v20 in r3.  Frame saves LR but NOT v20.
*/
.globl probe_vmx_jump
.type  probe_vmx_jump, @function
probe_vmx_jump:
    .localentry probe_vmx_jump, 0

    /* Standard non-leaf prologue. */
    mflr  %r0
    std   %r0, 16(%r1)
    stdu  %r1, -64(%r1)

    /* Build VMX sentinel 0xDEADBEEFCAFEBABE in r5, load into v20 via mtvsrd.
       VS52 = v20.  mtvsrd sets the *upper* 64 bits of the VSX register
       (i.e. the scalar portion); mfvsrd reads the same upper 64 bits. */
    lis   %r5, 0xDEAD
    ori   %r5, %r5, 0xBEEF
    sldi  %r5, %r5, 32
    lis   %r6, 0xCAFE
    ori   %r6, %r6, 0xBABE
    clrldi %r6, %r6, 32         /* lis sign-extends 0xCAFE; clear upper word */
    or    %r5, %r5, %r6
    mtvsrd 52, %r5              /* v20 = sentinel — NOT saved in prologue */

    /* Call jump_fcontext(fctx, NULL). */
    li    %r4, 0
    bl    jump_fcontext
    nop

    /* Epilogue: restore LR, deallocate frame, return v20 low bits in r3. */
    addi  %r1, %r1, 64
    ld    %r0, 16(%r1)
    mtlr  %r0
    mfvsrd %r3, 52
    blr

    .size probe_vmx_jump, .-probe_vmx_jump


/* ── probe_vmx_align_jump ────────────────────────────────────────────────── */
/* uint64_t probe_vmx_align_jump(fcontext_t fctx)
   Loads all-ones into v31 (vspltisw -1), calls jump_fcontext(fctx, 0) and
   returns v31's upper doubleword.  v31 is the FIRST VMX save slot.  If that
   slot is only 8-byte aligned (e.g. offset 184), stvx silently masks the
   effective address down to 176 -- the saved-PC slot -- and overwrites it
   with all-ones, so the later bctr jumps to garbage and the process crashes.
   A zero v31 would hide the bug, hence all-ones.
*/
.globl probe_vmx_align_jump
.type  probe_vmx_align_jump, @function
probe_vmx_align_jump:
    .localentry probe_vmx_align_jump, 0

    mflr  %r0
    std   %r0, 16(%r1)
    stdu  %r1, -64(%r1)

    vspltisw %v31, -1           /* v31 = 0xFFFF...FFFF (all 128 bits) */

    li    %r4, 0
    bl    jump_fcontext
    nop

    addi  %r1, %r1, 64
    ld    %r0, 16(%r1)
    mtlr  %r0
    mfvsrd %r3, 63              /* VS63 = v31, upper doubleword */
    blr

    .size probe_vmx_align_jump, .-probe_vmx_align_jump


/* ── probe_clobber_ctx ───────────────────────────────────────────────────── */
/* void probe_clobber_ctx(transfer_t t)
   Context entry function for the FPR/VMX probes.  It models what GCC 14
   auto-vectorised code (e.g. Beast header parsing inside an RGW fiber) does:
   it overwrites the non-volatile f14 and v20 and then switches back.
   A correct jump_fcontext restores the *caller's* f14/v20 on the way back,
   so the probe above must still see its own sentinel.  Without the fix the
   zeros written here leak into the caller (the original radosgw corruption).
   t.fctx arrives in r3.
*/
.globl probe_clobber_ctx
.type  probe_clobber_ctx, @function
probe_clobber_ctx:
    .localentry probe_clobber_ctx, 0

    mflr  %r0
    std   %r0, 16(%r1)
    stdu  %r1, -64(%r1)

    li    %r5, 0
    std   %r5, 32(%r1)
    lfd   %f14, 32(%r1)         /* f14 = 0.0 (clobber non-volatile FPR) */
    mtvsrd 52, %r5              /* v20 = 0   (clobber non-volatile VMX) */
    vxor  %v31, %v31, %v31      /* v31 = 0   (first VMX slot, see align probe) */

    li    %r4, 0
    bl    jump_fcontext         /* switch back; never returns */
    nop
    trap

    .size probe_clobber_ctx, .-probe_clobber_ctx


/* ── probe_entry_sp_ctx ──────────────────────────────────────────────────── */
/* void probe_entry_sp_ctx(transfer_t t)
   Context entry function that reports its own stack pointer.  It has no
   prologue, so r1 is exactly the value make_fcontext() + the first
   jump_fcontext() left for a freshly entered context.  The SP is passed back
   to the caller as the data argument of jump_fcontext (r4).
   t.fctx arrives in r3 and stays there for the jump.
*/
.globl probe_entry_sp_ctx
.type  probe_entry_sp_ctx, @function
probe_entry_sp_ctx:
    .localentry probe_entry_sp_ctx, 0

    mr    %r4, %r1
    bl    jump_fcontext         /* switch back; never returns */
    nop
    trap

    .size probe_entry_sp_ctx, .-probe_entry_sp_ctx

#elif defined(_CALL_LINUX)

/* ---------------------------------------------------------------------------
   ELFv1 (big-endian ppc64) variants of the same probes.

   Differences from ELFv2 that matter here:
     - functions are called through .opd descriptors,
     - jump_fcontext returns its 16-byte transfer_t through a hidden pointer
       in r3, so its arguments are r3 = &result, r4 = fctx, r5 = data,
     - a call is "bl sym; nop" (the linker may turn the nop into a TOC reload),
     - the minimum frame is 48 bytes of linkage + 64 bytes of parameter area.
   VMX sentinels are moved through memory (lvx/stvx) so no POWER8-only
   instruction is needed on a default big-endian cpu.

   Frame (160 bytes, r1 stays 16-byte aligned):
     r1+0..111  : linkage + parameter area
     r1+112     : transfer_t result written by jump_fcontext (16 bytes)
     r1+128     : 16-byte aligned scratch for lvx/stvx (and 8-byte scalars)
   --------------------------------------------------------------------------- */

.file "test_probe_ppc64_regpreserve.S"

/* double probe_fpr_jump(fcontext_t fctx) */
    .section ".opd","aw"
    .align 3
    .globl probe_fpr_jump
probe_fpr_jump:
    .quad   .L.probe_fpr_jump,.TOC.@tocbase,0
    .type   probe_fpr_jump,@function
    .text
    .align 2
.L.probe_fpr_jump:
    mflr  %r0
    std   %r0, 16(%r1)
    stdu  %r1, -160(%r1)

    lis   %r5, 0x4009
    ori   %r5, %r5, 0x21FB
    sldi  %r5, %r5, 32
    lis   %r6, 0x5444
    ori   %r6, %r6, 0x2D18
    or    %r5, %r5, %r6
    std   %r5, 128(%r1)
    lfd   %f14, 128(%r1)        /* f14 = pi -- NOT saved in prologue */

    mr    %r4, %r3              /* to = fctx */
    addi  %r3, %r1, 112         /* hidden transfer_t result */
    li    %r5, 0
    bl    jump_fcontext
    nop

    addi  %r1, %r1, 160
    ld    %r0, 16(%r1)
    mtlr  %r0
    fmr   %f1, %f14
    blr

/* uint64_t probe_vmx_jump(fcontext_t fctx) */
    .section ".opd","aw"
    .align 3
    .globl probe_vmx_jump
probe_vmx_jump:
    .quad   .L.probe_vmx_jump,.TOC.@tocbase,0
    .type   probe_vmx_jump,@function
    .text
    .align 2
.L.probe_vmx_jump:
    mflr  %r0
    std   %r0, 16(%r1)
    stdu  %r1, -160(%r1)

    lis   %r5, 0xDEAD
    ori   %r5, %r5, 0xBEEF
    sldi  %r5, %r5, 32
    lis   %r6, 0xCAFE
    ori   %r6, %r6, 0xBABE
    clrldi %r6, %r6, 32
    or    %r5, %r5, %r6
    std   %r5, 128(%r1)
    std   %r5, 136(%r1)
    addi  %r6, %r1, 128
    lvx   %v20, 0, %r6          /* v20 = sentinel -- NOT saved in prologue */

    mr    %r4, %r3
    addi  %r3, %r1, 112
    li    %r5, 0
    bl    jump_fcontext
    nop

    addi  %r6, %r1, 128
    stvx  %v20, 0, %r6
    ld    %r3, 128(%r1)         /* first doubleword of v20 */
    addi  %r1, %r1, 160
    ld    %r0, 16(%r1)
    mtlr  %r0
    blr

/* uint64_t probe_vmx_align_jump(fcontext_t fctx) */
    .section ".opd","aw"
    .align 3
    .globl probe_vmx_align_jump
probe_vmx_align_jump:
    .quad   .L.probe_vmx_align_jump,.TOC.@tocbase,0
    .type   probe_vmx_align_jump,@function
    .text
    .align 2
.L.probe_vmx_align_jump:
    mflr  %r0
    std   %r0, 16(%r1)
    stdu  %r1, -160(%r1)

    vspltisw %v31, -1           /* v31 = all ones */

    mr    %r4, %r3
    addi  %r3, %r1, 112
    li    %r5, 0
    bl    jump_fcontext
    nop

    addi  %r6, %r1, 128
    stvx  %v31, 0, %r6
    ld    %r3, 128(%r1)
    addi  %r1, %r1, 160
    ld    %r0, 16(%r1)
    mtlr  %r0
    blr

/* void probe_clobber_ctx(transfer_t t)  -- t.fctx arrives in r3 */
    .section ".opd","aw"
    .align 3
    .globl probe_clobber_ctx
probe_clobber_ctx:
    .quad   .L.probe_clobber_ctx,.TOC.@tocbase,0
    .type   probe_clobber_ctx,@function
    .text
    .align 2
.L.probe_clobber_ctx:
    mflr  %r0
    std   %r0, 16(%r1)
    stdu  %r1, -160(%r1)

    mr    %r4, %r3              /* to = t.fctx */
    li    %r5, 0
    std   %r5, 128(%r1)
    std   %r5, 136(%r1)
    lfd   %f14, 128(%r1)        /* f14 = 0.0 */
    addi  %r6, %r1, 128
    lvx   %v20, 0, %r6          /* v20 = 0 */
    vxor  %v31, %v31, %v31      /* v31 = 0 */

    addi  %r3, %r1, 112         /* hidden result; never written */
    bl    jump_fcontext         /* switch back; never returns */
    nop
    trap

/* void probe_entry_sp_ctx(transfer_t t)
   No prologue: r1 is exactly the SP a fresh context starts with.  It is
   passed back as the data argument (r5). */
    .section ".opd","aw"
    .align 3
    .globl probe_entry_sp_ctx
probe_entry_sp_ctx:
    .quad   .L.probe_entry_sp_ctx,.TOC.@tocbase,0
    .type   probe_entry_sp_ctx,@function
    .text
    .align 2
.L.probe_entry_sp_ctx:
    mr    %r5, %r1              /* data = entry SP */
    mr    %r4, %r3              /* to = t.fctx */
    mr    %r3, %r1              /* hidden result; never written */
    bl    jump_fcontext         /* switch back; never returns */
    nop
    trap

#endif /* _CALL_ELF == 2 / ELFv1 */

/* Mark that we don't need executable stack.  */
.section .note.GNU-stack,"",%progbits
