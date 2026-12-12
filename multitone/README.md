# Overtone as a Multitone member

`patcher/packs/Overtone-1.15-mt.json` makes **Overtone 1.15 (Multitone member)**: Overtone 1.15, unchanged, plus one
added code chunk that makes it a member of [Multitone](https://github.com/w0ts/multitone), registry line 5 (`OVTN`).
It is a port made and maintained by w0ts: each Overtone release is ported again (`build_mt.py --pack Overtone-X.Y`)
after it is published. Build it like any other pack:

    python3 patcher/patch.py --pack Overtone-1.15-mt Digitone_II_OS1.12.syx

Flashed alone, it is Overtone 1.15. Installed into a Multitone slot, stage 1 boots it as a guest.

## What the member adds

- **Its identity:** one MTFW descriptor (Multitone `spec/identity.md` 3.4): w0ts . Overtone . 1.15, number 5; it
  opens projects of Elektron . DN2 1.0 .. 1.12 and of w0ts . Overtone 1.15; it runs machine types 0..4 and 31..34.
- **The data rule** (Multitone `spec/data-rule.md`): every project save is stamped (who wrote it, the types its sounds
  use); the working project is checked at power-on and a project slot before it loads, with stock's own YES / NO window
  when another firmware wrote it.
- **The machine types:** Overtone's four machines keep their numbers in RAM and on the DSP (THRU 5, SOPHIE 6, LOOP 7,
  MACHINEDRUM 8), as in Overtone 1.15. On the +Drive, in projects and presets, they are stored as **31..34**, the
  block the registry gives Overtone (5..30 stay dn2mk2's). A sound stored as 5..8 loads as Overtone's machine only in
  a project no member stamped (the projects Overtone saved before it was a member); in a project another member
  stamped it loads as FM TONE, as stock loads a machine it does not have.
- **The 7D 03 receiver** (Multitone `docs/protocol-7d03.md`): INFO, installs into slots, PICK, ROUTE, FORGET, NOTE and
  the rest, as Multitone's other members answer them. RESTART is answered only while REMOTE CONTROL is ON (below);
  while it is OFF, RESTART is refused (status 1).
- **REMOTE CONTROL** in SETTINGS > SYSTEM > USB CONFIG (a fourth row, after stock's three; `csrc/ovset.c`,
  `csrc/ovusb.S`): ON by default; a FACTORY RESET from the start-up menu turns it OFF. It is kept on the +Drive in
  the member's own settings sector, OVSS (registry format line 26: one sector at END-0x17FF, END the device's last
  sector; magic `OVSS`, version 1, bit 0 of the flags word set while OFF, a check word). It is read once when the
  +Drive is up and written from the UI loop after a change.
- **The test channel** (`csrc/ovdbg.c`, `vendor/csrc/devtest`): the same test channel that Wishes, RIFT and
  Multitone's stage 1 carry (SysEx `F0 00 20 3C 7D 01`, USB only, commands 33..42). It answers BUILDINFO, PEEK
  (a whitelist of RAM), COUNTERS, TRACE, STATE, SCREEN (the frame on the glass), ARM and KEY (panel keys played
  through stock's own key entry, only after the host's ARM handshake; SETTINGS only with a destructive arm;
  disarmed after 300 s with no command). While REMOTE CONTROL is OFF, only the reads that show nothing answer.
  It writes nothing to flash, the +Drive or the frame. Left out, as in stage 1: the CPU profiler, the debug monitor
  and fault record, and the screen inverted while armed (PROFILE and MONITOR answer status 2). BUILDINFO's label is
  therefore stage 1's, `mt-stage1`, with Overtone's version, 1.15.
- **The healthy report:** booted by stage 1, after 30 s of UI it tells stage 1 it booted well.

## Sources

- `csrc/ovmt.c`, `csrc/ovmt.S`: the member glue (written for this port).
- `csrc/ovset.c`, `csrc/ovusb.S`: REMOTE CONTROL and OVSS (the pattern of w0ts' DigiRust port).
- `csrc/ovdbg.c`: the test channel's framing and its hooks (the pattern of dn2-wishes `csrc/multitone/s1dbg.c`).
- `vendor/csrc/`: Multitone's shared C, unchanged copies from dn2-wishes (`csrc/mtdata`, `csrc/multitone`,
  `csrc/safemode/stock7.h`, `csrc/devtest/devtest.c`, `devtest.h`, `whitelist.c`) and from w0ts' RIFT port
  (`csrc/multitone/guestrx.c`, `csrc/sampler/mtguest.c`), all AGPL-3.0-or-later. One change: the +Drive sector
  buffers that stock's driver fills by DMA (`slotchk112.c` head and stamp, `guestrx.c` sec, `mtguest.c` mtg_sec) are
  in BSS, which the platform loader zeroes, never in the chunk's image (dn2-wishes' RAM guard), as in w0ts' DigiRust
  and RIFT ports.
- `identity.py`: the descriptor's format (dn2-wishes `src/dnfw/multitone/identity.py`).
- `build_mt.py`: compiles the chunk (a ColdFire GCC: `m68k-linux-gnu-gcc`), writes the detours over stock 1.12 sites
  that Overtone 1.15 leaves as stock (its list `SITES`, each checked before it is written), adds the chunk to the
  MAIN OS, and writes the pack. The pack holds no 16-byte run of Elektron's file: our bytes that the stock file also
  holds (a compiler's common sequences) are copies from the user's own file, as Overtone's own packs do.

## Known limits

- In RAM and in Overbridge's machine field, Overtone's machines are 5..8 (as in 1.15).
- An Overtone preset (5..8) loaded into a project another member stamped loads as FM TONE.
- A project no member stamped is read as Overtone's too when another firmware flashed alone saved it (dn2mk2's
  own 5..8, for one): its 5..8 load as Overtone's machines.
- SysEx and Overbridge sound dumps were not checked: whether they go through the sound saver is not measured.
