"""Pack the ELKS dialogs and preview and retain WLINK's short calls only where the signed displacement fits.

A relative 16-bit call normally wraps IP. QEMU TCG can instead execute
code 64 KiB away. Compare WLINK's two link modes, keeping the far call
and its loader fixup wherever the short version would need to wrap.
"""
from pathlib import Path
from struct import pack, pack_into, unpack_from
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


def chain_fixups(program):
    """Resolve offsets now. Leave ELKS just one base fixup per segment.

    A segment word is unused until the executable starts. Thread words
    with the same source and destination together, ending at 0xffff.
    start.asm walks these lists before the first call into libc.
    """
    base = unpack_from("<I", program, 60)[0]
    ip, cs = unpack_from("<HH", program, base+20)
    layout = list(segments(program))
    if len(layout) != 5 or not 1 <= cs <= 5:
        raise ValueError("Expected five segments and the ELKS entry point")
    _, entry, size, flags = layout[cs-1]
    rows = ip + 5
    if (not flags & 0x100 or rows+60 > size or
            program[entry+ip:entry+rows+60] != b"\xeb\x3fEP\x05" + b"\xff"*60):
        raise ValueError("Missing relocation table in start.asm")

    heads = [[0xffff]*5 for _ in layout]
    unit = alignment(program)
    out = bytearray(program[:layout[0][1]])
    for source, (at, pos, length, flags) in enumerate(layout, 1):
        out.extend(b"\0" * (-len(out) % unit))
        pack_into("<H", out, at, len(out)//unit)
        start = len(out)
        out.extend(program[pos:pos+length])
        if source == cs:
            table = start + rows
        if not flags & 0x100:
            continue
        end = pos + length
        count = unpack_from("<H", program, end)[0]
        used = set()
        for j in range(count):
            kind, mode, offset, dest, target = unpack_from("<BBHHH", program, end+2+j*8)
            if (kind, mode) not in ((2, 0), (3, 0), (3, 4)) or not 1 <= dest <= 5:
                raise ValueError("Unsupported ELKS relocation")
            width = 4 if kind == 3 else 2
            field = range(offset, offset+width)
            if offset+width > length or not used.isdisjoint(field):
                raise ValueError("Overlapping or out-of-range fixup")
            used.update(field)
            if kind == 3:
                # Match execve_os2 for ordinary and additive far addresses.
                if mode == 4:
                    target += unpack_from("<H", out, start+offset)[0]
                pack_into("<H", out, start+offset, target & 0xffff)
                offset += 2
            pack_into("<H", out, start+offset, heads[source-1][dest-1])
            heads[source-1][dest-1] = offset

        if source != cs:
            # Leave the zero-filled screen cache to the NE loader.
            size = len(out[start:].rstrip(b"\0")) or 1
            if used:
                size = max(size, max(used)+1)
            del out[start+size:]
            pack_into("<HH", out, at+2, size, flags & ~0x100)
            continue
        out.extend(pack("<H", 5))
        for i in range(5):
            out.extend(pack("<BBHHH", 2, 0, rows+12*i, i+1, 0))
    for i, row in enumerate(heads):
        pack_into("<5H", out, table+12*i+2, *row)
    return out


if __name__ == "__main__":
    if sys.argv[1] == "--far":
        pack_far(Path(sys.argv[2]))
    else:
        path = Path(sys.argv[1])
        path.write_bytes(chain_fixups(compact(path.read_bytes(), Path(sys.argv[2]).read_bytes())))
