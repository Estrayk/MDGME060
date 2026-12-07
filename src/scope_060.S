/* Integer stereo PCM to 64 XY pairs per channel. MC68060, C stack ABI.
 * Inputs: 512 interleaved signed-16 frames. Picks every eighth frame.
 * No hardware access. SPDX-License-Identifier: MIT */
    .text
    .even
    .globl _scope_points_060
_scope_points_060:
    movem.l %d2-%d4/%a2,-(%sp)
    movea.l 20(%sp),%a0
    movea.l 24(%sp),%a1
    movea.l 28(%sp),%a2
    move.l 32(%sp),%d1
    move.l 36(%sp),%d2
    move.l 40(%sp),%d3
    addi.w #15,%d3
    moveq #63,%d4
1:
    move.w %d1,(%a1)+
    move.w (%a0),%d0
    asr.w #8,%d0
    asr.w #3,%d0
    neg.w %d0
    add.w %d3,%d0
    move.w %d0,(%a1)+
    move.w %d2,(%a2)+
    move.w 2(%a0),%d0
    asr.w #8,%d0
    asr.w #3,%d0
    neg.w %d0
    add.w %d3,%d0
    move.w %d0,(%a2)+
    lea 32(%a0),%a0
    addq.w #1,%d1
    addq.w #1,%d2
    dbra %d4,1b
    movem.l (%sp)+,%d2-%d4/%a2
    rts

    .even
    .globl _scope_points_md2x_060
_scope_points_md2x_060:
    movem.l %d2-%d4/%a2,-(%sp)
    movea.l 20(%sp),%a0
    movea.l 24(%sp),%a1
    movea.l 28(%sp),%a2
    move.l 32(%sp),%d1
    move.l 36(%sp),%d2
    move.l 40(%sp),%d3
    addi.w #15,%d3
    moveq #63,%d4
.Lmd2x_loop:
    move.w %d1,(%a1)+
    move.w (%a0),%d0
    asr.w #8,%d0
    asr.w #2,%d0
    cmpi.w #15,%d0
    ble.s 1f
    moveq #15,%d0
1:
    cmpi.w #-16,%d0
    bge.s 2f
    moveq #-16,%d0
2:
    neg.w %d0
    add.w %d3,%d0
    move.w %d0,(%a1)+
    move.w %d2,(%a2)+
    move.w 2(%a0),%d0
    asr.w #8,%d0
    asr.w #2,%d0
    cmpi.w #15,%d0
    ble.s 1f
    moveq #15,%d0
1:
    cmpi.w #-16,%d0
    bge.s 2f
    moveq #-16,%d0
2:
    neg.w %d0
    add.w %d3,%d0
    move.w %d0,(%a2)+
    lea 32(%a0),%a0
    addq.w #1,%d1
    addq.w #1,%d2
    dbra %d4,.Lmd2x_loop
    movem.l (%sp)+,%d2-%d4/%a2
    rts
