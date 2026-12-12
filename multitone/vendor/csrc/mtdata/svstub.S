| Multitone's services, a guest's forwarders (services.h, svstub.c): each puts its entry's index in d0 and goes to
| sv_go, which asks mt_sv (the check, once a boot) and, when the entry is offered, jumps to it with the caller's
| stack as it came (the arguments where the C caller put them, its return address on top): the service returns to
| the caller. Not offered: d0 0 and back, nothing called (every service here answers "nothing" with 0: no identity,
| no write, no SIDECAR bytes; mt_sid_begin's 0 only lets a caller feed forwarders that do nothing). 8 bytes a
| forwarder.

        .macro  FWD name, idx
        .section .text.\name,"ax"
        .globl  \name
\name:  moveq   #\idx, %d0
        jmp     sv_go
        .endm

        FWD     mt_sid_begin, 1
        FWD     mt_sid_feed_le, 3
        FWD     mt_sid_end, 4
        FWD     mt_sp_head_put, 5
        FWD     mt_sp_store, 7
        FWD     mt_sp_cmd, 11              | (not offered: its caller set the status, guestrx.c)
        FWD     mt_ids_poll, 12
        FWD     mt_ids_lib_put, 13
        FWD     mt_ids_uin_start, 14
        FWD     mt_ids_uin_slot, 15

        .section .text.sv_go,"ax"
sv_go:  move.l  %d2, -(%sp)
        move.l  %d0, %d2
        move.l  %d0, -(%sp)
        jsr     mt_sv
        addq.l  #4, %sp
        tst.l   %d0
        beq.s   1f
        movea.l %d0, %a0
        lsl.l   #3, %d2                 | the entry's fn: the table + 24 + 8 x index (no scale-8 index)
        movea.l 24(%a0,%d2.l), %a0
        move.l  (%sp)+, %d2
        jmp     (%a0)
1:      move.l  (%sp)+, %d2
        rts
