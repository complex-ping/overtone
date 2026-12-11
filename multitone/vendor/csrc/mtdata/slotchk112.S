| Multitone's slot check on stock 1.12 (slotchk112.c): the two detours, each entered by a `jmp` from the stock site
| (so the stack is as the stock code left it), each replaying what it replaced.

        .text

| ProjectManager's interactive load 0x4009DD8C(slot, cb, a, b), its entry (was: link.w %fp,#-164 ;
| movem.l %d2-%d7/%a2-%a5,(%sp)): mt_slotchk_load(&args) says whether the load begins now. d0, d1, a0, a1 are the
| callee's at a function's entry; both callers drop d0 (the load's own answer is 0 at its end, 0x4009e062).
        .globl  mt_slotchk_load_hook
mt_slotchk_load_hook:
        pea     4(%sp)
        jsr     mt_slotchk_load
        addq.l  #4, %sp
        tst.l   %d0
        bne.s   1f
        rts                                     | asked first: nothing loads now (d0 = 0)
1:      link.w  %fp, #-164
        movem.l %d2-%d7/%a2-%a5, (%sp)
        jmp     0x4009DD94

| MmcFs::isWriteProtected 0x4012D888(fs, slot), its entry (was: lea -24(%sp),%sp ; movem.l %d2-%d5,(%sp)): a slot
| opened read-only this session (mt_ro_bits, 0..127) answers 1, as a slot stock protects; any other goes to stock.
        .globl  mt_ro_wp_hook
mt_ro_wp_hook:
        move.l  8(%sp), %d0
        cmpi.l  #128, %d0
        bcc.s   1f                              | 128 (the temp slot), and any other value: stock's answer
        move.l  %d0, %d1
        lsr.l   #5, %d1
        lsl.l   #2, %d1
        lea     mt_ro_bits, %a0
        move.l  (%a0,%d1.l), %d1
        btst    %d0, %d1                        | (the bit number modulo 32)
        beq.s   1f
        addq.l  #1, mt_ro_refusals
        moveq   #1, %d0
        rts
1:      lea     -24(%sp), %sp
        movem.l %d2-%d5, (%sp)
        jmp     0x4012D890
