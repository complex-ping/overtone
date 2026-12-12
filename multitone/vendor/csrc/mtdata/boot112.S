| Multitone on stock 1.12 (boot112.c): the hooks' glue, the same in Wishes and stage 1. Each replaces one whole
| stock instruction (6 bytes) and keeps every register stock reads after it.

        .text
| 0x400bb4a0 `move.l %d0,0x405ce858` (the empty project's "Write project MRAM" request) -> jsr mt112_mram_store:
| stored as stock while not held; else kept for the answer. Stock writes CCR again before it reads it (0x400bb4a6).
        .globl  mt112_mram_store
mt112_mram_store:
        tst.l   mt112_armed
        bne.s   1f
        move.l  %d0, 0x405ce858
        rts
1:      move.l  %d0, mt112_mram_d0
        moveq   #1, %d1                 | (d1: scratch at the function's return, 0x400bb4aa..)
        move.l  %d1, mt112_mram_held
        rts

| 0x4002f170 `jsr 0x400f2008` (the power-off write's bank picked) -> jsr mt112_next: stock's while not held; else
| deferred to the answer (0x40296048 stays -1: the power-fail handler 0x400f19b4 writes no image). 0x400f2008 uses
| d0, d1 only; so does this.
        .globl  mt112_next
mt112_next:
        tst.l   mt112_armed
        bne.s   1f
        jmp     0x400f2008
1:      moveq   #1, %d1                 | (d1: 0x400f2008 uses it too)
        move.l  %d1, mt112_next_held
        rts

| 0x40040282 `lea 52(%sp),%sp ; rts` (stock's slot write 0x40040190(project, slot, cb), its one exit) -> jmp
| mt112_slot_tail: replayed, then mt112_slot_written(slot, result) and stock's result in d0. d1, a0, a1 are scratch
| for its callers (a C function's return).
        .globl  mt112_slot_tail
mt112_slot_tail:
        lea     52(%sp), %sp
        move.l  %d0, -(%sp)
        move.l  %d0, -(%sp)
        move.l  16(%sp), -(%sp)         | the slot (8(%sp) at the rts: the return, the project, the slot)
        jsr     mt112_slot_written
        addq.l  #8, %sp
        move.l  (%sp)+, %d0
        rts
