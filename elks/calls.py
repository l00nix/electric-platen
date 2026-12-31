"""Pack the ELKS dialogs and preview and retain WLINK's short calls only where the signed displacement fits.

A relative 16-bit call normally wraps IP. QEMU TCG can instead execute
code 64 KiB away. Compare WLINK's two link modes, keeping the far call
and its loader fixup wherever the short version would need to wrap.
"""
from pathlib import Path
from struct import pack_into, unpack_from
import sys


def pack_far(path):
    """Make a named code segment match Watcom's far tables before WLINK lays it out.

    In 8086 real mode instructions and tables can occupy the same segment.
    The code_seg pragma chooses the class but WCC emits byte-aligned public
    code. WLINK needs paragraph-aligned private segments to combine it with
    the tables. Change only the OMF SEGDEF attributes and record checksum.
    WLINK still resolves every address and generates the loader fixups.
    """
    obj = bytearray(path.read_bytes())
    names = [b""]
    start = matches = 0
    while start < len(obj):
        kind, length = unpack_from("<BH", obj, start)
        end = start + 3 + length
        if not length or end > len(obj):
            raise ValueError("Invalid OMF record")
        pos = start + 3
        if kind == 0x96:  # LNAMES, one length byte per string
            while pos < end-1:
                size = obj[pos]
                names.append(obj[pos+1:pos+1+size])
                pos += 1 + size
        elif kind == 0x98 and length == 7:  # 16-bit SEGDEF, short name indices
            attr, size, name, cls, _ = unpack_from("<BHBBB", obj, pos)
            if names[name] in (b"EP_PREVIEW", b"EP_FILES", b"EP_FORMS", b"EP_STYLES", b"EP_TOOLS", b"EP_WINDOWS"):
                if names[cls] != b"FAR_DATA" or attr != 0x28 or not size or sum(obj[start:end]) % 256:
                    raise ValueError("Unexpected far segment")
                obj[pos] = 0x60
                obj[end-1] = -sum(obj[start:end-1]) % 256
                matches += 1
        start = end
    if matches != 1:
        raise ValueError("Expected one named Watcom far code segment")
    path.write_bytes(obj)


def alignment(data):
    """WLINK can switch from four to eight bytes when fixups push
    one of the two images beyond 256 KiB. A fixup is eight bytes."""
    base = unpack_from("<I", data, 60)[0]
    shift = unpack_from("<H", data, base+50)[0]
    if data[base:base+2] != b"NE" or shift not in (2, 3):
        raise ValueError("Expected a 4- or 8-byte aligned NE image")
    return 1 << shift


def segments(data):
    """Read the NE segment table of a stripped Open Watcom program."""
    base = unpack_from("<I", data, 60)[0]
    unit = alignment(data)
    table = base + unpack_from("<H", data, base+34)[0]
    count = unpack_from("<H", data, base+28)[0]
    for i in range(count):
        at = table + i*8
        offset, length, flags, _ = unpack_from("<4H", data, at)
        yield at, offset*unit, length, flags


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
        pack_into("<H", out, at, (off-removed)//alignment(program))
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
    if sys.argv[1] == "--far":
        pack_far(Path(sys.argv[2]))
    else:
        path = Path(sys.argv[1])
        path.write_bytes(compact(path.read_bytes(), Path(sys.argv[2]).read_bytes()))
