#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-or-later
"""Make Overtone's Multitone member pack (patcher/packs/Overtone-<v>-mt.json) from Overtone's own pack.

    python3 multitone/build_mt.py Digitone_II_OS1.12.syx [--pack Overtone-1.15] [--out OUT_DIR]

Needs Python 3.11+ and a ColdFire GCC (m68k-linux-gnu-gcc, binutils; CROSS=<prefix> to name another). It:
  1. makes Overtone's build from the stock file with patcher/patch.py's own code, and takes its MAIN OS (unpacked);
  2. compiles the member chunk (multitone/csrc: ovmt.c, ovmt.S; third_party/multitone/kit/csrc: Multitone's shared C,
     the Multitone kit, a git submodule)
     to run at LOAD, with this build's MTFW descriptor (spec/identity.md 3.4; identity.py) compiled in;
  3. detours the stock 1.12 sites in SITES into it, each checked to hold the bytes Overtone's build has there first,
     and adds the chunk to the MAIN OS's DNFW area as one more CODE chunk (the platform loader copies it, zeroes its
     BSS; no init);
  4. packs the MAIN OS (aPLib, the pack's chain depth) and records the parse, keeps the DSP program (section 7)
     exactly as Overtone's pack makes it, seals the file with patcher/_dnfw, and writes the new pack (copies from the
     stock file, Overtone's pack's own bytes, our bytes; no 16-byte run of the stock file in its literals) and the
     .syx it makes, which patch.py --pack ID makes again byte for byte.

Overtone's code and its DSP program are not changed. What the member adds is in multitone/csrc/ovmt.c's header."""
from __future__ import annotations

import argparse
import base64
import hashlib
import json
import os
import pathlib
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import zlib

HERE = pathlib.Path(__file__).resolve().parent
ROOT = HERE.parent
sys.path.insert(0, str(ROOT / "patcher"))
sys.path.insert(0, str(HERE))

import patch as P                      # noqa: E402  (patcher/patch.py: Overtone's patcher)
import identity as I                   # noqa: E402  (Multitone's identity forms, dn2-wishes src/dnfw/multitone)

BASE = 0x40000400                      # MAIN OS's address
STOCK_LEN = 3196288                    # stock 1.12's MAIN OS: the DNFW area follows
LOAD = 0x46910000                      # the member chunk: above Overtone's 0x46800000..0x469070bc, below 0x46a00000
LOAD_END = 0x46980000                  # (the emulator harnesses' scratch from 0x46a00000; stock never writes here)
VERSION = "1.15"
DATE = "2026-12-11"                    # the build date in the descriptor (layout 2): fixed, the pack is reproducible
NUMBER, BRAND, NAME = 5, "w0ts", "Overtone"
OWN_TYPES = (31, 34)                   # THRU 31, SOPHIE 32, LOOP 33, MACHINEDRUM 34 (stored; 5..8 in RAM)
TYPES_RUN = frozenset(range(5)) | frozenset(range(31, 35))
# the formats it writes (Multitone registry/formats.txt): its own first, OVSS (REMOTE CONTROL, ovset.c: one sector,
# END-0x17FF, END the device's last sector), then the kernel's: the root, the stamps, the slots, the cells.
# (format, first, last, their base: "" absolute, "END" from the device's last sector)
RANGES = (("OVSS", -0x17FF, -0x17FF, "END"),
          ("MTRO", 0x4D8000, 0x4D8000, ""), ("MTWS", 0x4D8001, 0x4D8082, ""), ("MTSL", 0x4DC000, 0x5D7FFF, ""),
          ("DN2W", 0x5D8000, 0x5EE7FF, ""))

CPU = "5475"
CFLAGS = [f"-mcpu={CPU}", "-Os", "-std=gnu11", "-ffreestanding", "-fno-builtin", "-nostdlib", "-fno-pic",
          "-fno-common", "-fno-tree-loop-distribute-patterns", "-ffunction-sections", "-fdata-sections",
          "-fomit-frame-pointer", "-fno-asynchronous-unwind-tables", "-Wall", "-Wextra", "-Werror"]
# Multitone's shared C: the Multitone kit, a git submodule pinned to a commit (third_party/multitone/kit/README.md;
# AGPL-3.0-or-later OR MIT, kit/LICENSE). A fresh checkout: git submodule update --init third_party/multitone
V = ROOT / "third_party" / "multitone" / "kit" / "csrc"
SOURCES = [HERE / "csrc/ovmt.c", HERE / "csrc/ovmt.S", HERE / "csrc/ovset.c", HERE / "csrc/ovusb.S",
           HERE / "csrc/ovdbg.c",
           V / "devtest/devtest.c", V / "devtest/whitelist.c",
           V / "mtdata/record.c", V / "mtdata/stamp.c", V / "mtdata/boot.c", V / "mtdata/boot112.c",
           V / "mtdata/slotchk.c", V / "mtdata/slotchk112.c", V / "mtdata/boot112.S", V / "mtdata/slotchk112.S",
           V / "mtdata/svstub.c", V / "mtdata/svstub.S",
           V / "mtdata/sidecar.c",                  # SIDECAR (16): its own copy (MT_SV_OWN)
           V / "multitone/s1quest.c", V / "multitone/guestrx.c", V / "multitone/msg.c", V / "sampler/mtguest.c"]
DEFINES = {"MT112_DMA": "({ extern unsigned char ovm_dma[]; ovm_dma; })",   # boot112.c: its sector
           "MT_SEC_BSS": "1",              # guestrx.c sec, slotchk112.c head/stamp: in BSS (stock's DMA fills them)
           "MT_SV_OWN": "1",               # svstub.S: no forwarders; SIDECAR answered without stage 1
           "MT_RX_NUMBER": f"{NUMBER}u",   # guestrx.c: INFO's registry number
           "MT_RX_NO_PAUSE": "1",          # no install box (Overtone has no page of its own for it)
           "MT_RX_NO_HEALTHY": "1",        # the healthy report is mtguest.c's
           # RESTART answered only while REMOTE CONTROL (USB CONFIG, ovset.c) is ON
           "MT_RX_REMOTE": "({ extern unsigned char set_remote; set_remote != 0u; })",
           "DT_STAGE1": "1",               # the test channel built as Multitone's stage 1 builds it (ovdbg.c)
           "MOD_VERSION": '"1.15"'}         # BUILDINFO's version: Overtone's
LINK = """SECTIONS
{{
  . = 0x{base:08x};
  __image_start = .;
  .text : {{ *(.text .text.*) }}
  __text_end = .;
  .rodata : ALIGN(4) {{ *(.rodata .rodata.*) }}
  __rodata_end = .;
  .data : ALIGN(4) {{ __data_start = .; *(.data .data.*) }}
  . = ALIGN(4);
  __image_end = .;
  .bss (NOLOAD) : ALIGN(4) {{ __bss_start = .; *(.bss .bss.*) . = ALIGN(4); __bss_end = .; }}
  /DISCARD/ : {{ *(.comment) *(.note*) *(.eh_frame*) *(.gnu*) }}
}}
"""

# (stock VA, the bytes Overtone 1.15's build holds there, the opcode, the symbol, what): a jsr / jmp each over whole
# instructions, nops to their length; around 0x4002e464 the push before it and the test after it are checked too
SITES = (
    (0x400CF0F2, "23c04243989c", "4eb9", "ovm_late", "the boot routine's eMMC-ready store (before the working project)"),
    (0x4002E464, "4eb946808942", "4eb9", "ovm_poll", "the UI loop's redraw test (Overtone's own call there)"),
    (0x4012197A, "47f940207f9e", "4eb9", "ovm_rx_hook", "stock's SysEx router (the 7D 03 receiver)"),
    (0x400DF58C, "322b00ec7141", "4ef9", "mt1_ps_load_stub", "the project settings LOAD"),
    (0x400DF89E, "700224807001", "4ef9", "mt1_ps_save_stub", "the project settings SAVE (the stamp)"),
    (0x400BB4A0, "23c0405ce858", "4eb9", "mt112_mram_store", "the empty project's MRAM request (the hold)"),
    (0x4002F170, "4eb9400f2008", "4eb9", "mt112_next", "the power-off write's bank pick (the hold)"),
    (0x40040282, "4fef00344e75", "4ef9", "mt112_slot_tail", "the slot write's exit (the slot's stamp)"),
    (0x4009DD8C, "4e56ff5c48d73cfc", "4ef9", "ovm_slot_load_hook", "ProjectManager's interactive load (5.3)"),
    (0x4012D888, "4fefffe848d7003c", "4ef9", "mt_ro_wp_hook", "MmcFs::isWriteProtected (a slot opened read-only)"),
    (0x40042ED2, "2f052f034ebabc8a", "4ef9", "mt1_pj_loaded_stub", "a project LOAD that succeeded"),
    (0x40042AF0, "2eae000c2f0a4ebac06a", "4ef9", "mt1_pj_new_stub", "NEW sets its slot"),
    (0x400DD412, "102b00f42200", "4eb9", "ovt_type_in_stub", "the sound loader reads the stored type"),
    (0x400DD8B2, "156b00de00f4", "4eb9", "ovt_type_out_stub", "the sound saver stores the type"),
    (0x40105220, "205242a72f06", "4ef9", "ovs_rebuild", "USB CONFIG's rebuild: REMOTE CONTROL added (ovset.c)"),
)
CONTEXT = ((0x4002E462, "2f0a"), (0x4002E46A, "588f4a00"))
SYMBOLS = ["ovm_mem", "ovm_desc", "mt112_state", "mt112_armed", "mt112_asked", "mt112_verdict", "mt_sc_state",
           "mt_sc_checks", "mtg_state", "mtg_calls", "mt_rx", "ovt_type_in", "ovt_type_out", "ovm_boot", "smp_er_lock",
           "mt1_switches", "ovm_dma", "mt_healthy", "mt_guest_poll", "mt_sc_asks", "mt_sc_line", "mt_sc_why",
           "mt_sc_no", "mt_sc_yes", "mt_sc_loads", "mt_ro_bits", "mt_ro_refusals", "set_remote", "ovs_reads",
           "ovs_writes", "ovs_items", "ovs_changes", "ovs_item", "ovm_dbg_poll", "dt_rx", "dt_sw"]


class BuildError(Exception):
    pass


def tool(name: str) -> str:
    exe = os.environ.get("CROSS", "m68k-linux-gnu-") + name
    if not shutil.which(exe):
        raise BuildError(f"{exe} not found: a ColdFire GCC and binutils are needed (CROSS=<prefix>)")
    return exe


def run(args: list[str]) -> str:
    r = subprocess.run(args, capture_output=True, text=True)
    if r.returncode:
        raise BuildError(f"{' '.join(args[:2])}: {r.stderr.strip()[:2000]}")
    return r.stdout


def descriptor() -> I.Descriptor:
    v = I.pack_version(VERSION)
    opens = (I.Opens("Elektron", "DN2", I.pack_version("1.0"), I.pack_version("1.12")),
             I.Opens(BRAND, NAME, v, v))
    ranges = tuple(I.DeclaredRange(lo, hi, base, base, f) for f, lo, hi, base in RANGES)
    return I.Descriptor(I.Identity(NUMBER, v, BRAND, NAME), OWN_TYPES, TYPES_RUN, opens, ranges, DATE)


def compile_chunk(desc: bytes) -> tuple[bytes, int, dict[str, int]]:
    """-> (the chunk's bytes, its BSS, its symbols), linked at LOAD"""
    defines = dict(DEFINES, MT_FW_DESC="{" + ",".join(str(b) for b in desc) + "}")
    flags = CFLAGS + [f"-I{V / 'mtdata'}", f"-I{V / 'multitone'}", f"-I{V / 'devtest'}"]
    flags += [f"-D{k}={v}" for k, v in defines.items()]
    with tempfile.TemporaryDirectory(prefix="ovmt_") as tmp:
        d = pathlib.Path(tmp)
        objs = []
        for i, src in enumerate(SOURCES):
            o = d / f"{i}_{src.stem}.o"
            run([tool("gcc"), *flags, "-c", str(src), "-o", str(o)])
            objs.append(str(o))
        (d / "link.ld").write_text(LINK.format(base=LOAD))
        elf = d / "out.elf"
        entries = sorted({s for _, _, _, s, _ in SITES} | {"ovm_mem", "ovm_desc"})
        run([tool("gcc"), f"-mcpu={CPU}", "-nostdlib", "-static", "-Wl,--no-warn-rwx-segments", "-Wl,--gc-sections",
             *(f"-Wl,--undefined={e}" for e in entries), "-T", str(d / "link.ld"), *objs, "-o", str(elf)])
        run([tool("objcopy"), "-O", "binary", "-R", ".bss", str(elf), str(d / "out.bin")])
        syms = {}
        for line in run([tool("nm"), "--defined-only", str(elf)]).splitlines():
            m = re.match(r"([0-9a-fA-F]+) \w (\S+)$", line.strip())
            if m:
                syms[m.group(2)] = int(m.group(1), 16)
        dis = run([tool("objdump"), "-d", "-m", "m68k:cfv4e", str(elf)])
        image = (d / "out.bin").read_bytes() if (d / "out.bin").exists() else b""
    bad = [ln for ln in dis.splitlines() if re.search(r":[lw]:8\)", ln) or re.match(r"^\s*[0-9a-f]+:\s+f[23][0-9a-f]{2}\b", ln)]
    if bad:
        raise BuildError("instructions the DN2's ColdFire does not run (scale 8, FPU):\n" + "\n".join(bad[:10]))
    want = syms["__image_end"] - LOAD
    image += bytes(want - len(image))
    bss = syms["__bss_end"] - syms["__bss_start"]
    if LOAD + len(image) + bss > LOAD_END:
        raise BuildError(f"the chunk ends at 0x{LOAD + len(image) + bss:08x}, past 0x{LOAD_END:08x}")
    missing = [e for e in entries if e not in syms]
    if missing:
        raise BuildError(f"not defined: {missing}")
    return image, bss, syms


def edit_main(main: bytes, chunk: bytes, bss: int, syms: dict[str, int]) -> bytes:
    """Overtone's MAIN OS -> the member's: the sites detoured, the chunk added to the DNFW area"""
    img = bytearray(main[:STOCK_LEN])
    for va, want in CONTEXT:
        if img[va - BASE:va - BASE + len(want) // 2].hex() != want:
            raise BuildError(f"0x{va:08x}: not Overtone 1.15's bytes ({want})")
    for va, old, op, sym, what in SITES:
        n = len(old) // 2
        if img[va - BASE:va - BASE + n].hex() != old:
            raise BuildError(f"{what}: 0x{va:08x} holds {img[va - BASE:va - BASE + n].hex()}, not {old}")
        new = bytes.fromhex(op) + struct.pack(">I", syms[sym])
        img[va - BASE:va - BASE + n] = new + bytes.fromhex("4e71") * ((n - len(new)) // 2)
    area = main[STOCK_LEN:]
    if area[:4] != b"DNFW":
        raise BuildError("Overtone's MAIN OS has no DNFW area after stock's")
    total, count = struct.unpack_from(">II", area, 4)
    entries = [struct.unpack_from(">4sII", area, 12 + 12 * i) for i in range(count)]
    blobs = [area[off:off + n] for _, off, n in entries]
    code = struct.pack(">IIII", LOAD, len(chunk), bss, 0) + chunk
    entries.append((b"CODE", 0, len(code)))
    blobs.append(code)
    head = 12 + 12 * len(entries)
    out, at, table = bytearray(), head, []
    for (cid, _, n), blob in zip(entries, blobs):
        table.append(struct.pack(">4sII", cid, at, n))
        out += blob
        at += n
    new_area = b"DNFW" + struct.pack(">II", head + len(out), len(entries)) + b"".join(table) + out
    return bytes(img) + new_area


def pack_section(data: bytes, depth: int) -> tuple[bytes, bytes]:
    """-> (the aPLib stream, its parse): patcher/_dnfw's packer, its literals and matches recorded as patch.py's
    replay reads them (a literal run of n: 2n; a match of L at offset o: 2L + 1, then o)"""
    from _dnfw.codec import aplibpack
    toks: list[tuple[int, int]] = []
    W = aplibpack._Writer
    lit0, match0 = W.literal, W.match

    def literal(self, b):
        toks.append((0, 1))
        return lit0(self, b)

    def match(self, offset, length, last):
        toks.append((offset, length))
        return match0(self, offset, length, last)

    W.literal, W.match = literal, match
    try:
        stream = aplibpack.pack(data, chain_depth=depth)
    finally:
        W.literal, W.match = lit0, match0
    parse = bytearray()

    def varint(v):
        while v >= 0x80:
            parse.append(v & 0x7F | 0x80)
            v >>= 7
        parse.append(v)

    run_n = 0
    for o, n in toks:
        if o == 0:
            run_n += 1
            continue
        if run_n:
            varint(2 * run_n)
            run_n = 0
        varint(2 * n + 1)
        varint(o)
    if run_n:
        varint(2 * run_n)
    if P.replay(data, bytes(parse)) != stream:
        raise BuildError("the recorded parse does not replay to the packer's stream")
    return stream, bytes(parse)


def _slice(old_list: list, lo: int, hi: int) -> list:
    """OLD's copies of its bytes lo..hi"""
    out, pos = [], 0
    for s, o, n in old_list:
        a, b = pos, pos + n
        pos = b
        x, y = max(a, lo), min(b, hi)
        if x < y:
            out.append([s, o + (x - a), y - x])
    return out


def _stock_hits(pieces: list[bytes], pool: dict[int, bytes]) -> dict[bytes, tuple[int, int]]:
    """every 16-byte window of our bytes that the stock file's sections hold -> (section, its first offset there)"""
    wins = {p[k:k + 16] for p in pieces for k in range(len(p) - 15)}
    hits: dict[bytes, tuple[int, int]] = {}
    for sid, data in pool.items():
        for k in range(len(data) - 15):
            w = data[k:k + 16]
            if w in wins and w not in hits:
                hits[w] = (sid, k)
    return hits


def _encode(piece: bytes, hits: dict, pool: dict[int, bytes], lit: bytearray) -> list:
    """our bytes as the pack's copies: a run the stock file holds (16 bytes or more: a compiler's common sequence)
    copied from the user's own file, every other byte appended to LIT"""
    out, k, start = [], 0, 0

    def flush(end: int) -> None:
        if end > start:
            out.append([-1, len(lit), end - start])
            lit.extend(piece[start:end])

    while k < len(piece):
        hit = hits.get(piece[k:k + 16])
        if hit is None:
            k += 1
            continue
        flush(k)
        sid, off = hit
        n = 16
        while k + n < len(piece) and off + n < len(pool[sid]) and piece[k + n] == pool[sid][off + n]:
            n += 1
        out.append([sid, off, n])
        k += n
        start = k
    flush(len(piece))
    return out


def _no_stock_run(ours: bytes, pool: dict[int, bytes]) -> None:
    """patch.py's promise: no 16-byte run of the stock file in a pack's literals"""
    if _stock_hits([ours], pool):
        raise BuildError("our literals hold 16 bytes of the stock file")


def instructions(new: bytes, old: bytes, old_list: list, lit: bytearray, pool: dict[int, bytes]) -> list:
    """the copy list of NEW (edit_main's): OLD's own copies where NEW holds OLD's bytes (stock's part at the same place,
    Overtone's CODE chunks after the longer table), our bytes appended to LIT (or copied from the stock file where it
    holds 16 or more of them in a row)"""
    out: list = []

    k = 0
    while k < STOCK_LEN:
        j = k
        while j < STOCK_LEN and new[j] == old[j]:
            j += 1
        out += _slice(old_list, k, j)
        k = j
        while j < STOCK_LEN and new[j] != old[j]:
            j += 1
        if j > k:
            out.append(new[k:j])
        k = j
    o_total, o_count = struct.unpack_from(">II", old, STOCK_LEN + 4)
    n_total, n_count = struct.unpack_from(">II", new, STOCK_LEN + 4)
    o_head, n_head = 12 + 12 * o_count, 12 + 12 * n_count
    out.append(new[STOCK_LEN:STOCK_LEN + n_head])            # the area's header and table
    body = o_total - o_head
    if new[STOCK_LEN + n_head:STOCK_LEN + n_head + body] != old[STOCK_LEN + o_head:STOCK_LEN + o_total]:
        raise BuildError("Overtone's CODE chunks did not move whole")
    out += _slice(old_list, STOCK_LEN + o_head, STOCK_LEN + o_total)
    out.append(new[STOCK_LEN + n_head + body:])             # the member chunk
    if STOCK_LEN + n_total != len(new):
        raise BuildError("the area's length")
    hits = _stock_hits([e for e in out if isinstance(e, bytes)], pool)
    lit0 = len(lit)
    flat: list = []
    for e in out:
        flat += _encode(e, hits, pool, lit) if isinstance(e, bytes) else [e]
    _no_stock_run(bytes(lit[max(0, lit0 - 15):]), pool)
    merged: list = []
    for e in flat:
        if merged and merged[-1][0] == e[0] and merged[-1][1] + merged[-1][2] == e[1]:
            merged[-1][2] += e[2]
        else:
            merged.append(e)
    return merged


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("stock", type=pathlib.Path, help="Digitone_II_OS1.12.syx (Elektron's original)")
    ap.add_argument("--pack", default="Overtone-1.15", help="Overtone's pack the member is made from")
    ap.add_argument("--out", type=pathlib.Path, default=pathlib.Path("."), help="where the .syx and a report go")
    a = ap.parse_args()
    packs = P.packs()
    base = packs[a.pack]
    raw = a.stock.read_bytes()
    fw, jobs = P.prepare(base, raw)
    old3 = next(j for j in jobs if j[0] == 3)[2]
    desc = descriptor().pack()
    chunk, bss, syms = compile_chunk(desc)
    if chunk.count(desc) != 1:
        raise BuildError("the descriptor is not in the chunk exactly once")
    new3 = edit_main(old3, chunk, bss, syms)
    if I.find(old3)[0]:
        raise BuildError("Overtone's MAIN OS already carries an MTFW descriptor")
    found = I.find(new3)[0]
    if len(found) != 1 or found[0][1].pack() != desc:
        raise BuildError(f"the member's MAIN OS carries {len(found)} MTFW descriptors that check, not this one alone")
    from _dnfw.firmware.load import load
    secs = {s.id: s for s in load(raw).container.sections}
    pool = {3: bytes(secs[3].unpack()), 7: bytes(secs[7].unpack())}
    lit = bytearray(zlib.decompress(base64.b64decode(base["lit"])))
    list3 = instructions(new3, old3, base["sections"]["3"], lit, pool)
    print(f"chunk {len(chunk):,} B + {bss:,} B BSS at 0x{LOAD:08x}; MAIN OS {len(old3):,} -> {len(new3):,} B; "
          f"packing it (chain depth {base['chain_depth']})...", flush=True)
    stream, parse3 = pack_section(new3, base["chain_depth"])
    mt_id = a.pack + "-mt"
    pack = {"pack": base.get("pack", 1), "id": mt_id, "title": base["title"] + " (Multitone member)",
            "stock_sha256": base["stock_sha256"], "out_sha256": "", "out_name": mt_id + ".syx",
            "chain_depth": base["chain_depth"],
            "parse": {"3": base64.b64encode(zlib.compress(parse3, 9)).decode(), "7": base["parse"]["7"]},
            "sections": {"3": list3, "7": base["sections"]["7"]},
            "lit": base64.b64encode(zlib.compress(bytes(lit), 9)).decode()}
    fw2, jobs2 = P.prepare(dict(pack, out_sha256="0" * 64), raw)
    got3 = next(j for j in jobs2 if j[0] == 3)[2]
    if got3 != new3:
        raise BuildError("the pack's section 3 does not rebuild the member's MAIN OS")
    from _dnfw.firmware import build
    z = {sid: P._compress(j) for sid, j in ((j[0], j) for j in jobs2)}
    out = build.build(fw2, z)
    pack["out_sha256"] = hashlib.sha256(out).hexdigest()
    again = P.finish(pack, fw2, z)
    if again != out:
        raise BuildError("the pack does not make the same file twice")
    a.out.mkdir(parents=True, exist_ok=True)
    (ROOT / "patcher/packs" / f"{mt_id}.json").write_text(json.dumps(pack, indent=1) + "\n")
    (a.out / pack["out_name"]).write_bytes(out)
    (a.out / f"{mt_id}.main.bin").write_bytes(new3)
    sym = {k: f"0x{syms[k]:08x}" for k in sorted(set(SYMBOLS) | {s for _, _, _, s, _ in SITES}) if k in syms}
    report = {"pack": mt_id, "out_sha256": pack["out_sha256"], "load": f"0x{LOAD:08x}", "chunk": len(chunk), "bss": bss,
              "end": f"0x{LOAD + len(chunk) + bss:08x}", "text_end": f"0x{syms['__text_end']:08x}",
              "data_start": f"0x{syms['__data_start']:08x}", "symbols": sym,
              "sites": [{"va": f"0x{va:08x}", "was": old, "to": s, "what": w} for va, old, _, s, w in SITES],
              "descriptor": desc.hex(), "section3_stream": len(stream)}
    (a.out / f"{mt_id}.json").write_text(json.dumps(report, indent=1) + "\n")
    print(f"wrote patcher/packs/{mt_id}.json and {a.out / pack['out_name']} (sha256 {pack['out_sha256']})")
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except BuildError as e:
        raise SystemExit(f"build_mt: {e}")
