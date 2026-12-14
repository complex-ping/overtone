"""A firmware's identity (spec/identity.md): the MTID record, the open list, and the MTFW descriptor a member's build
carries in its MAIN OS so that a file says which registry line it is.

Every word is big-endian (the ColdFire's order, as the link and the records). Standard library only.
"""
from __future__ import annotations

import struct
import zlib
from dataclasses import dataclass

MTFW = b"MTFW"
LAYOUT = 1
LAYOUT_DATE = 2                                # 2026-11-28: layout 1 + the build date (12 B: "YYYY-MM-DD", 2 zeros)
DATE_BYTES = 12
BODY = struct.Struct(">HHI16s16s")             # the MTID body: number, flags, version, brand, name (40 B)
OPEN = struct.Struct(">16s16sII8x")            # an open-list entry: brand, name, min, max, reserved (48 B)
RANGE = struct.Struct(">iiBBH8s")              # a declared range: first, last, their bases, 0, format id (20 B)
HEAD = struct.Struct(">4sHH")                  # 'MTFW', layout, size (with the CRC)
MID = struct.Struct(">BBH16sHH")               # own types lo, hi, range count, types run (128 bits), open count, 0
OPEN_MAX = 16
RANGE_MAX = 64
BASES = ("", "END", "CEIL")


def pack_version(text: str) -> int:
    """'0.72.1' -> 0x00480100: major, minor, patch, build, a byte each (so an unsigned compare orders them)"""
    parts = [int(x) for x in text.split(".")]
    if not 1 <= len(parts) <= 4 or any(not 0 <= p <= 255 for p in parts):
        raise ValueError(f"version {text!r}: 1 to 4 numbers of 0..255")
    parts += [0] * (4 - len(parts))
    return parts[0] << 24 | parts[1] << 16 | parts[2] << 8 | parts[3]


def version_text(v: int) -> str:
    p = [v >> 24 & 255, v >> 16 & 255, v >> 8 & 255, v & 255]
    while len(p) > 2 and p[-1] == 0:
        p.pop()
    return ".".join(str(x) for x in p)


def _text(b: bytes) -> str:
    return b.split(b"\0", 1)[0].decode("ascii", "replace")


def _field(s: str) -> bytes:
    b = s.encode("ascii")
    if len(b) > 16:
        raise ValueError(f"{s!r}: at most 16 ASCII characters")
    return b.ljust(16, b"\0")


@dataclass(frozen=True)
class Identity:
    number: int
    version: int
    brand: str
    name: str

    def pack(self) -> bytes:
        return BODY.pack(self.number, 0, self.version, _field(self.brand), _field(self.name))

    def text(self) -> str:
        return f"{self.brand} . {self.name} . {version_text(self.version)}"


@dataclass(frozen=True)
class Opens:
    brand: str
    name: str
    lo: int
    hi: int

    def takes(self, who: Identity) -> bool:
        """spec/identity.md §2: the same brand and name byte for byte, the version between min and max"""
        return who.brand == self.brand and who.name == self.name and self.lo <= who.version <= self.hi


@dataclass(frozen=True)
class DeclaredRange:
    first: int
    last: int
    first_base: str
    last_base: str
    format: str


@dataclass(frozen=True)
class Descriptor:
    identity: Identity
    own_types: tuple[int, int] | None
    types_run: frozenset[int]
    opens: tuple[Opens, ...]
    ranges: tuple[DeclaredRange, ...]
    date: str = ""                             # "YYYY-MM-DD": layout 2 (the receiver copies it into the slot's MTID)

    def pack(self) -> bytes:
        lo, hi = self.own_types if self.own_types else (0xFF, 0xFF)
        bits = 0
        for t in self.types_run:
            bits |= 1 << (127 - t)
        body = (self.identity.pack()
                + MID.pack(lo, hi, len(self.ranges), bits.to_bytes(16, "big"), len(self.opens), 0)
                + b"".join(OPEN.pack(_field(o.brand), _field(o.name), o.lo, o.hi) for o in self.opens)
                + b"".join(RANGE.pack(r.first, r.last, BASES.index(r.first_base), BASES.index(r.last_base), 0,
                                      r.format.encode("ascii").ljust(8, b"\0")) for r in self.ranges))
        if self.date:
            d = self.date.encode("ascii")
            if len(d) != 10 or d[4:5] != b"-" or d[7:8] != b"-":
                raise ValueError(f"date {self.date!r}: YYYY-MM-DD")
            body += d.ljust(DATE_BYTES, b"\0")
        size = HEAD.size + len(body) + 4
        blob = HEAD.pack(MTFW, LAYOUT_DATE if self.date else LAYOUT, size) + body
        return blob + struct.pack(">I", zlib.crc32(blob) & 0xFFFFFFFF)


class DescriptorError(ValueError):
    pass


def parse(b: bytes, at: int = 0) -> Descriptor:
    """the MTFW descriptor at B[AT:] -> its fields; DescriptorError when it does not check"""
    if len(b) < at + HEAD.size + BODY.size + MID.size + 4:
        raise DescriptorError("too short for a descriptor")
    magic, layout, size = HEAD.unpack_from(b, at)
    if magic != MTFW or layout not in (LAYOUT, LAYOUT_DATE):
        raise DescriptorError(f"not an MTFW descriptor of layout {LAYOUT} or {LAYOUT_DATE}")
    if size > len(b) - at or size < HEAD.size + BODY.size + MID.size + 4:
        raise DescriptorError(f"size {size} runs past the image")
    blob = b[at:at + size]
    if struct.unpack_from(">I", blob, size - 4)[0] != zlib.crc32(blob[:-4]) & 0xFFFFFFFF:
        raise DescriptorError("its CRC-32 does not check")
    o = HEAD.size
    number, _flags, version, brand, name = BODY.unpack_from(blob, o)
    o += BODY.size
    lo, hi, nr, bits, no, _ = MID.unpack_from(blob, o)
    o += MID.size
    extra = DATE_BYTES if layout == LAYOUT_DATE else 0
    if no > OPEN_MAX or nr > RANGE_MAX or o + no * OPEN.size + nr * RANGE.size + extra + 4 != size:
        raise DescriptorError("its counts do not match its size")
    opens = []
    for _ in range(no):
        ob, on, omin, omax = OPEN.unpack_from(blob, o)
        opens.append(Opens(_text(ob), _text(on), omin, omax))
        o += OPEN.size
    ranges = []
    for _ in range(nr):
        first, last, fb, lb, _z, fid = RANGE.unpack_from(blob, o)
        if fb >= len(BASES) or lb >= len(BASES):
            raise DescriptorError("a range with an unknown base")
        ranges.append(DeclaredRange(first, last, BASES[fb], BASES[lb], _text(fid)))
        o += RANGE.size
    n = int.from_bytes(bits, "big")
    run = frozenset(t for t in range(128) if n >> (127 - t) & 1)
    own = None if (lo, hi) == (0xFF, 0xFF) else (lo, hi)
    date = _text(blob[size - 4 - DATE_BYTES:size - 4]) if extra else ""
    return Descriptor(Identity(number, version, _text(brand), _text(name)), own, run, tuple(opens), tuple(ranges),
                      date)


def find(img: bytes) -> tuple[list[tuple[int, Descriptor]], int]:
    """every MTFW descriptor in IMG that checks -> [(offset, descriptor)], and how many 'MTFW' did not check"""
    good, bad, at = [], 0, img.find(MTFW)
    while at >= 0:
        try:
            good.append((at, parse(img, at)))
        except DescriptorError:
            bad += 1
        at = img.find(MTFW, at + 1)
    return good, bad
