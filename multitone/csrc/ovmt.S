| SPDX-License-Identifier: AGPL-3.0-or-later
| Overtone as a Multitone member (ovmt.c): the detours. Each is entered by a jsr or jmp that build_mt.py writes over
| stock 1.12's bytes (Overtone 1.15 leaves every one of these sites as stock has it but the UI loop's, which it already
| calls itself), and each replays what it replaced. The member sites and their replays are stage 1's stock 1.12
| member's (dn2-wishes csrc/multitone/s1hook.S) and RIFT's (csrc/sampler/mtlate.S).

        .text

| 0x400cf0f2 `move.l %d0,0x4243989c` (the block driver's result, where the boot routine's paths meet; 6 bytes) ->
| `jsr ovm_late`: the store replayed, then the working project's check before stock reads it. Stock reads none of
| d0, d1, a0 or a1 there before writing them (0x400cf0f8 moveq #64,%d0); ovm_boot is C and keeps the others.
        .globl  ovm_late
ovm_late:
        move.l  %d0, 0x4243989c
        jsr     ovm_boot
        rts

| 0x4002e464 `jsr 0x46808942` (Overtone's own call in the UI loop's redraw test, the screen pushed) -> `jsr ovm_poll`
| (C: the screen is its argument, its answer in d0 as the redraw test's).

| 0x4012197a `lea 0x40207f9e,%a3` (stock's SysEx router, the MIDI task; a0 = a1 = the message, d1 its length, d2 its
| source: kept) -> `jsr ovm_rx_hook`: the 7D 03 receiver (guestrx.c mt_rx), then the test channel 7D 01 (ovdbg.c;
| both read the message only), then the lea.
        .globl  ovm_rx_hook
ovm_rx_hook:
        lea     -20(%sp), %sp
        movem.l %d0-%d2/%a0-%a1, (%sp)
        move.l  %d2, -(%sp)
        move.l  %d1, -(%sp)
        move.l  %a0, -(%sp)
        jsr     ovm_rx                          | (ovdbg.c: the receiver, then the test channel)
        lea     12(%sp), %sp
        movem.l (%sp), %d0-%d2/%a0-%a1
        lea     20(%sp), %sp
        lea     0x40207f9e, %a3
        rts

| The project settings' LOAD and SAVE (s1hook.S's, a jmp each; d0-d1/a0-a1 kept):
|   0x400df58c  move.w 236(%a3),%d1 ; mvs.w %d1,%d0      a2 live, a3 stored (a branch target: the jmp replaces it)
|   0x400df89e  moveq #2,%d0 ; move.l %d0,(%a2) ; moveq #1,%d0   a2 stored, a3 live (after stock zeroed the tail)
        .globl  mt1_ps_load_stub
mt1_ps_load_stub:
        lea     -16(%sp), %sp
        movem.l %d0-%d1/%a0-%a1, (%sp)
        move.l  %a3, -(%sp)
        move.l  %a2, -(%sp)
        jsr     mt1_ps_load
        addq.l  #8, %sp
        movem.l (%sp), %d0-%d1/%a0-%a1
        lea     16(%sp), %sp
        move.w  236(%a3), %d1
        mvs.w   %d1, %d0
        jmp     0x400df592

        .globl  mt1_ps_save_stub
mt1_ps_save_stub:
        lea     -16(%sp), %sp
        movem.l %d0-%d1/%a0-%a1, (%sp)
        move.l  %a3, -(%sp)
        move.l  %a2, -(%sp)
        jsr     mt1_ps_save
        addq.l  #8, %sp
        movem.l (%sp), %d0-%d1/%a0-%a1
        lea     16(%sp), %sp
        moveq   #2, %d0
        move.l  %d0, (%a2)
        moveq   #1, %d0
        jmp     0x400df8a4

| Stock's project switches, counted for the hold (boot112.c mt112_switched):
|   0x40042ED2  move.l %d5,-(%sp) ; move.l %d3,-(%sp) ; jsr 0x4003EB62     (a LOAD and its temp slot's write succeeded)
|   0x40042AF0  move.l 12(%fp),(%sp) ; move.l %a2,-(%sp) ; jsr 0x4003EB62  (NEW sets its slot: no stored 5..8 in it)
| d0 is dead after both; the pushes stay for stock's own pops.
        .globl  mt1_pj_loaded_stub
mt1_pj_loaded_stub:
        move.l  %d5, -(%sp)
        move.l  %d3, -(%sp)
        jsr     0x4003EB62
        addq.l  #1, mt1_switches
        jmp     0x40042EDA

        .globl  mt1_pj_new_stub
mt1_pj_new_stub:
        move.l  12(%fp), (%sp)
        move.l  %a2, -(%sp)
        jsr     0x4003EB62
        addq.l  #1, mt1_switches
        lea     -16(%sp), %sp
        movem.l %d0-%d1/%a0-%a1, (%sp)
        jsr     ovm_new
        movem.l (%sp), %d0-%d1/%a0-%a1
        lea     16(%sp), %sp
        jmp     0x40042AFA

| ProjectManager's interactive load 0x4009DD8C(slot, cb, a, b), its entry -> `jmp ovm_slot_load_hook`: whether the
| slot's 5..8 are Overtone's (ovm_slot_load: the slot's stamp), then slotchk112.S's own entry, which replays stock's
| first instruction (link.w %fp,#-164 ; movem.l %d2-%d7/%a2-%a5,(%sp)). The stack is the caller's: 4(%sp) the slot.
        .globl  ovm_slot_load_hook
ovm_slot_load_hook:
        lea     -16(%sp), %sp
        movem.l %d0-%d1/%a0-%a1, (%sp)
        move.l  20(%sp), -(%sp)
        jsr     ovm_slot_load
        addq.l  #4, %sp
        movem.l (%sp), %d0-%d1/%a0-%a1
        lea     16(%sp), %sp
        jmp     mt_slotchk_load_hook

| The sound loader 0x400dd34e, past its value loop: 0x400dd412 `move.b 244(%a3),%d0 ; move.l %d0,%d1` (a3 the stored
| sound, a2 the live one; 6 bytes) -> `jsr ovt_type_in_stub`: d0's low byte = the live type for the stored one
| (ovt_type_in), its other bytes as the move.b left them, d1 = d0; stock's own bound test follows (0x400dd418). d2 (the
| bound, Overtone's moveq #10), a0..a3 kept.
        .globl  ovt_type_in_stub
ovt_type_in_stub:
        move.b  244(%a3), %d0
        lea     -12(%sp), %sp
        movem.l %d0/%a0-%a1, (%sp)
        moveq   #0, %d1
        move.b  244(%a3), %d1
        move.l  %d1, -(%sp)
        jsr     ovt_type_in
        addq.l  #4, %sp
        move.l  %d0, %d1
        movem.l (%sp), %d0/%a0-%a1
        lea     12(%sp), %sp
        move.b  %d1, %d0
        move.l  %d0, %d1
        rts

| The sound saver's copy of the type: 0x400dd8b2 `move.b 222(%a3),244(%a2)` (a3 the live sound, a2 the stored one;
| 6 bytes) -> `jsr ovt_type_out_stub`: the stored byte is ovt_type_out's; every register kept (the saver's next
| instruction, 0x400dd8b8, copies byte 223).
        .globl  ovt_type_out_stub
ovt_type_out_stub:
        lea     -16(%sp), %sp
        movem.l %d0-%d1/%a0-%a1, (%sp)
        moveq   #0, %d0
        move.b  222(%a3), %d0
        move.l  %d0, -(%sp)
        jsr     ovt_type_out
        addq.l  #4, %sp
        move.b  %d0, 244(%a2)
        movem.l (%sp), %d0-%d1/%a0-%a1
        lea     16(%sp), %sp
        rts
