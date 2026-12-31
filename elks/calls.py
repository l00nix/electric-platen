"""Retain WLINK's short calls only where the signed displacement fits.

A relative 16-bit call normally wraps IP. QEMU TCG can instead execute
code 64 KiB away. Compare WLINK's two link modes, keeping the far call
and its loader fixup wherever the short version would need to wrap.
"""
from pathlib import Path
from struct import pack_into, unpack_from
import sys


def segments(data):
    """Read the NE segment table of a stripped Open Watcom program."""
    base = unpack_from("<I", data, 60)[0]
    if data[base:base+2] != b"NE" or unpack_from("<H", data, base+50)[0] != 2:
        raise ValueError("Expected a 4-byte aligned NE image")
    table = base + unpack_from("<H", data, base+34)[0]
    count = unpack_from("<H", data, base+28)[0]
    for i in range(count):
        at = table + i*8
        offset, length, flags, _ = unpack_from("<4H", data, at)
        yield at, offset*4, length, flags


def short_call(code, target, start):
    """Only use WLINK's own PUSH CS and CALL, including any padding."""
    if code[:2] == b"\x0e\xe8" and code[4:] == b"\x90":
        end = 4
    elif code[:3] == b"\x0e\x3e\xe8":
        end = 5
    else:
        return False
    return start + end + unpack_from("<h", code, end-2)[0] == target


def compact(program, fast):
    """Delete redundant fixups. Nothing moves within a loaded segment."""
    out = bytearray(program)
    removed = 0
    regular = list(segments(fast))
    full = list(segments(program))
    if len(full) != len(regular):
        raise ValueError("Link modes produced different segment counts")
    for index, (at, off, length, flags) in enumerate(full, 1):
        _, other, size, mode = regular[index-1]
        if not length or length != size or mode != flags:
            raise ValueError("Unexpected segment layout")
        pack_into("<H", out, at, (off-removed)//4)
        if flags & 1 or not flags & 0x100:
            continue
        table = off + length
        count = unpack_from("<H", program, table)[0]
        kept = bytearray()
        for i in range(count):
            record = table + 2 + 8*i
            kind, mode, offset, segment, target = unpack_from("<BBHHH", program, record)
            start = offset - 1
            call = fast[other+start:other+start+5]
            # Internal far address (NEFIXSRC_FARADDR), no addend, a
            # direct CALL within this code segment. Leave data alone.
            if (kind == 3 and mode == 0 and segment == index and target < length
                    and 0 <= start <= length-5
                    and program[off+start] == 0x9a and short_call(call, target, start)):
                dest = off-removed+start
                out[dest:dest+5] = call
            else:
                kept += program[record:record+8]
        table -= removed
        pack_into("<H", out, table, len(kept)//8)
        out[table+2:table+2+count*8] = kept
        removed += count*8 - len(kept)
    return out


if __name__ == "__main__":
    path = Path(sys.argv[1])
    path.write_bytes(compact(path.read_bytes(), Path(sys.argv[2]).read_bytes()))
