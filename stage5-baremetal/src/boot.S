/* ARM64 bare-metal startup for Pixel 7a (lynx / Tensor G2 gs201).
 * Starts with the 64-byte ARM64 Linux Image header (including the harmless
 * "MZ" stub matching Stage 3/4) so ABL loads and jumps to it natively.
 *
 * Includes early visual color-band checkpoints on framebuffer 0xfac00000:
 *   Band 0 (rows   0..119) RED     : ABL entered _start
 *   Band 1 (rows 120..239) ORANGE  : watchdogs disabled
 *   Band 2 (rows 240..359) YELLOW  : self-relocated to 0xA0000000
 *   Band 3 (rows 360..479) GREEN   : EL1 entered cleanly
 *   Band 4 (rows 480..599) CYAN    : MMU + D/I caches active
 *   Fault  (rows 2160..2399) MAGENTA: exception vector hit
 */
.section .text.boot, "ax"
.global _image_start
.global _start
.global _vectors
.global L1_TABLE
.global L2_TABLE

_image_start:
    .word   0xfa405a4d                      /* 0x00: code0 ("MZ" ccmp x18, x0, #0xd, pl) */
    b       _start                          /* 0x04: code1 */
    .quad   0                               /* 0x08: text_offset */
    .quad   _image_end - _image_start       /* 0x10: image_size */
    .quad   0x0a                            /* 0x18: flags (LE, 4K pages, anywhere) */
    .quad   0                               /* 0x20: res2 */
    .quad   0                               /* 0x28: res3 */
    .quad   0                               /* 0x30: res4 */
    .ascii  "ARM\x64"                       /* 0x38: magic */
    .word   0                               /* 0x3c: res5 */

.balign 16
_start:
    /* Mask all interrupts immediately */
    msr     daifset, #0xf
    mov     x19, x0                         /* Save DTB pointer */

    /* Record initial boot CurrentEL in x20 */
    mrs     x20, CurrentEL
    lsr     x20, x20, #2

    /* Park any secondary CPU */
    mrs     x1, mpidr_el1
    tst     x1, #0xff
    b.ne    _halt

    /* Band 0 (RED): proves ABL jumped to _start + display trigger & FB work */
    mov     x10, #0
    mov     x11, #120
    movz    w12, #0x0000
    movk    w12, #0xFFFF, lsl #16
    bl      _paint_band

    /* Disable cluster 0 & 1 watchdogs (0x10060000, 0x10070000) immediately:
     * clear ENABLE (bit 5), INTEN (bit 2), RSTEN (bit 0) -> mask ~0x25 */
    mov     w3, #0x25
    movz    x1, #0x1006, lsl #16
    ldr     w2, [x1]
    bic     w2, w2, w3
    str     w2, [x1]

    movz    x1, #0x1007, lsl #16
    ldr     w2, [x1]
    bic     w2, w2, w3
    str     w2, [x1]
    dsb     sy

    /* Band 1 (ORANGE): watchdogs disabled */
    mov     x10, #120
    mov     x11, #120
    movz    w12, #0x8000
    movk    w12, #0xFFFF, lsl #16
    bl      _paint_band

    /* Self-relocate image from load address (x1) to linked address 0xA0000000 (x2) */
    adr     x1, _image_start
    ldr     x2, =_image_start
    ldr     x3, =_copy_end
    sub     x4, x3, x2                      /* x4 = byte count */
    cmp     x1, x2
    b.eq    _copy_done
    b.hi    _copy_fwd

    /* x1 < x2: copy backwards in case ranges overlap */
    add     x5, x1, x4
    add     x6, x2, x4
_copy_bwd_loop:
    cbz     x4, _copy_done
    ldp     x7, x8, [x5, #-16]!
    stp     x7, x8, [x6, #-16]!
    sub     x4, x4, #16
    b       _copy_bwd_loop

_copy_fwd:
    mov     x5, x1
    mov     x6, x2
_copy_fwd_loop:
    cbz     x4, _copy_done
    ldp     x7, x8, [x5], #16
    stp     x7, x8, [x6], #16
    sub     x4, x4, #16
    b       _copy_fwd_loop

_copy_done:
    /* Clean+invalidate relocated range so I-cache and DRAM are coherent */
    ldr     x10, =_image_start
    ldr     x11, =_copy_end
    bl      _clean_inv_range
    dsb     sy
    ic      iallu
    dsb     sy
    isb

    ldr     x0, =_relocated
    br      x0

_relocated:
    /* Band 2 (YELLOW): relocated to 0xA0000000 */
    mov     x10, #240
    mov     x11, #120
    movz    w12, #0xFF00
    movk    w12, #0xFFFF, lsl #16
    bl      _paint_band

    /* If entered at EL2, drop cleanly to EL1h (VHE-safe sequence) */
    mrs     x1, CurrentEL
    lsr     x1, x1, #2
    cmp     x1, #2
    b.ne    _el1_entry

    /* Install EL2 exception vectors for fault visibility */
    ldr     x1, =_vectors
    msr     vbar_el2, x1
    isb

    /* Reset SCTLR_EL2 to safe non-MMU/non-cache state */
    ldr     x1, =0x30c50830
    msr     sctlr_el2, x1
    isb

    /* Enable AArch64 in EL1 (RW=1, E2H=0) and synchronize before EL1/EL2 ops */
    mov     x1, #(1 << 31)
    msr     hcr_el2, x1
    isb

    /* Allow EL1 access to generic timers */
    mrs     x1, cnthctl_el2
    orr     x1, x1, #3
    msr     cnthctl_el2, x1
    msr     cntvoff_el2, xzr

    /* Clear hypervisor traps and stage-2 translation */
    mov     x1, #0x33ff
    msr     cptr_el2, x1
    msr     mdcr_el2, xzr
    msr     hstr_el2, xzr
    msr     vttbr_el2, xzr

    /* Clean EL1 control state and install EL1 vectors before eret */
    ldr     x1, =0x30d00800
    msr     sctlr_el1, x1
    ldr     x1, =_vectors
    msr     vbar_el1, x1
    isb

    /* Return to EL1h with DAIF masked */
    mov     x1, #0x3c5
    msr     spsr_el2, x1
    ldr     x1, =_el1_entry
    msr     elr_el2, x1
    eret

_el1_entry:
    /* Ensure EL1 vectors are installed (covers direct EL1 entry too) */
    ldr     x1, =_vectors
    msr     vbar_el1, x1
    isb

    /* Band 3 (GREEN): EL1 entered cleanly */
    mov     x10, #360
    mov     x11, #120
    movz    w12, #0xFF00
    movk    w12, #0xFF00, lsl #16
    bl      _paint_band

    /* Enable FP/NEON in EL1 */
    mov     x1, #(3 << 20)
    msr     cpacr_el1, x1
    isb

    /* Zero BSS (includes L1_TABLE & L2_TABLE) */
    ldr     x1, =_bss_start
    ldr     x2, =_bss_end
_bss_loop:
    cmp     x1, x2
    b.hs    _bss_done
    stp     xzr, xzr, [x1], #16
    b       _bss_loop
_bss_done:

    /* Set stack pointer */
    ldr     x1, =_stack_top
    mov     sp, x1

    /* Build identity MMU tables:
     * L1[0] 0x00000000..0x3FFFFFFF: Device-nGnRnE (WDT, DECON0, GPIO)
     * L1[1] 0x40000000..0x7FFFFFFF: Device-nGnRnE
     * L1[2] 0x80000000..0xBFFFFFFF: Normal WB Inner-Shareable (code/stack @ 0xA0000000)
     * L1[3] 0xC0000000..0xFFFFFFFF: -> L2_TABLE (2MB granularity)
     *       L2[0..463]   0xC0000000..0xF9FFFFFF: Normal WB
     *       L2[464..479] 0xFA000000..0xFBFFFFFF: Normal NC Write-Combining (0xfac00000 FB!)
     *       L2[480..511] 0xFC000000..0xFFFFFFFF: Device-nGnRnE
     */
    ldr     x1, =L1_TABLE
    ldr     x2, =L2_TABLE

    ldr     x3, =0x0060000000000401         /* Device-nGnRnE, AF=1, UXN/PXN */
    str     x3, [x1, #0]
    ldr     x4, =0x0060000040000401
    str     x4, [x1, #8]

    ldr     x5, =0x0000000080000705         /* Normal WB, SH=3, AF=1, Exec */
    str     x5, [x1, #16]

    orr     x6, x2, #0x3                    /* Table descriptor -> L2_TABLE */
    str     x6, [x1, #24]

    /* Populate 512 x 2MB L2 entries for 0xC0000000..0xFFFFFFFF */
    movz    x7, #0xc000, lsl #16            /* Base PA 0xC0000000 */
    mov     x8, #0                          /* Index */
    ldr     x9, =0x0060000000000705         /* Normal WB, SH=3, AF=1, UXN/PXN */
    ldr     x10, =0x0060000000000609        /* Normal NC (WC), Attr2, SH=2, AF=1, UXN/PXN */
    ldr     x11, =0x0060000000000401        /* Device-nGnRnE, Attr0, AF=1, UXN/PXN */
_l2_loop:
    cmp     x8, #464
    b.lo    _l2_wb
    cmp     x8, #480
    b.lo    _l2_wc
    orr     x12, x7, x11
    b       _l2_store
_l2_wb:
    orr     x12, x7, x9
    b       _l2_store
_l2_wc:
    orr     x12, x7, x10
_l2_store:
    str     x12, [x2, x8, lsl #3]
    add     x7, x7, #0x200000
    add     x8, x8, #1
    cmp     x8, #512
    b.lo    _l2_loop

    /* Eliminate ALL stale ABL cache lines across code/data/BSS/pagetables/stack
     * before enabling MMU + D/I caches. */
    ldr     x10, =_image_start
    ldr     x11, =_stack_top
    bl      _clean_inv_range
    dsb     sy
    ic      iallu
    dsb     sy
    isb

    /* Enable MMU + D/I caches */
    ldr     x3, =0x000000000044ff00         /* Attr0=0x00, Attr1=0xFF, Attr2=0x44 */
    msr     mair_el1, x3
    ldr     x3, =0x0000000200803519         /* T0SZ=25, 4KB, WB, Inner, IPS=40b, EPD1=1 */
    msr     tcr_el1, x3
    msr     ttbr0_el1, x1
    isb
    tlbi    vmalle1
    dsb     sy
    isb

    mrs     x3, sctlr_el1
    orr     x3, x3, #(1 << 0)               /* M: MMU enable */
    orr     x3, x3, #(1 << 2)               /* C: D-cache enable */
    orr     x3, x3, #(1 << 12)              /* I: I-cache enable */
    bic     x3, x3, #(1 << 1)               /* A: disable strict alignment fault */
    msr     sctlr_el1, x3
    dsb     sy
    isb

    /* Band 4 (CYAN): MMU + D/I caches active */
    mov     x10, #480
    mov     x11, #120
    movz    w12, #0xFFFF
    movk    w12, #0xFF00, lsl #16
    bl      _paint_band

    /* Enter Rust! x0 = saved DTB ptr, x1 = boot EL */
    mov     x0, x19
    mov     x1, x20
    bl      rust_main

_halt:
    wfe
    b       _halt

/* Leaf helper: _clean_inv_range(x10 = start, x11 = end)
 * Aligns start down to 64-byte line boundary and runs dc civac across [start, end).
 * Clobbers only x10. */
_clean_inv_range:
    bic     x10, x10, #63
1:
    cmp     x10, x11
    b.hs    2f
    dc      civac, x10
    add     x10, x10, #64
    b       1b
2:
    dsb     sy
    ret

/* Leaf helper: _paint_band(x10 = row_start, x11 = row_count, w12 = ARGB)
 * Triggers DECON0 (0x1c240030 <- 0x3061), fills rows in 0xfac00000 with w12,
 * cleans cache lines with dc cvac, and re-triggers DECON0.
 * Clobbers only x10..x15. */
_paint_band:
    movz    w14, #0x0030
    movk    w14, #0x1c24, lsl #16
    mov     w15, #0x3061
    str     w15, [x14]
    dsb     sy

    movz    x13, #0xfac0, lsl #16
    mov     x14, #4320
    madd    x13, x10, x14, x13              /* base = 0xfac00000 + row_start * 4320 */
    madd    x14, x11, x14, x13              /* end  = base + row_count * 4320 */
1:
    str     w12, [x13], #4
    tst     x13, #63
    b.ne    2f
    sub     x15, x13, #64
    dc      cvac, x15
2:
    cmp     x13, x14
    b.lo    1b

    dsb     sy
    movz    w14, #0x0030
    movk    w14, #0x1c24, lsl #16
    mov     w15, #0x3061
    str     w15, [x14]
    dsb     sy
    ret

/* Exception vector table (2KB aligned, 16 entries x 128 bytes) */
.balign 2048
_vectors:
    .balign 128
    b       _exc_trap                       /* Current EL SP0: Sync */
    .balign 128
    b       _exc_trap                       /* Current EL SP0: IRQ */
    .balign 128
    b       _exc_trap                       /* Current EL SP0: FIQ */
    .balign 128
    b       _exc_trap                       /* Current EL SP0: SError */
    .balign 128
    b       _exc_trap                       /* Current EL SPx: Sync */
    .balign 128
    b       _exc_trap                       /* Current EL SPx: IRQ */
    .balign 128
    b       _exc_trap                       /* Current EL SPx: FIQ */
    .balign 128
    b       _exc_trap                       /* Current EL SPx: SError */
    .balign 128
    b       _exc_trap                       /* Lower EL AArch64: Sync */
    .balign 128
    b       _exc_trap                       /* Lower EL AArch64: IRQ */
    .balign 128
    b       _exc_trap                       /* Lower EL AArch64: FIQ */
    .balign 128
    b       _exc_trap                       /* Lower EL AArch64: SError */
    .balign 128
    b       _exc_trap                       /* Lower EL AArch32: Sync */
    .balign 128
    b       _exc_trap                       /* Lower EL AArch32: IRQ */
    .balign 128
    b       _exc_trap                       /* Lower EL AArch32: FIQ */
    .balign 128
    b       _exc_trap                       /* Lower EL AArch32: SError */

_exc_trap:
    /* Paint bottom band (rows 2160..2399) BRIGHT MAGENTA to signal a fault */
    mov     x10, #2160
    mov     x11, #240
    movz    w12, #0x00FF
    movk    w12, #0xFFFF, lsl #16
    bl      _paint_band
    b       _halt

.section .bss.pagetables, "aw", @nobits
.balign 4096
L1_TABLE:
    .skip 4096
.balign 4096
L2_TABLE:
    .skip 4096
