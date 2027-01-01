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

    Instructions and constant tables share a readable code segment.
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
    """Only the kernel can relocate executable segments in protected mode.

    Share a DGROUP pointer across direct far calls to the same function.
    At startup only the writable segment needs its chains filled in.
    Segment four contains code and constants, never mutable data.
    """
    base = unpack_from("<I", program, 60)[0]
    ip, cs = unpack_from("<HH", program, base+20)
    layout = list(segments(program))
    if len(layout) != 5 or not 1 <= cs <= 3 or unpack_from("<H", program, base+14)[0] != 5:
        raise ValueError("Expected four code segments and DGROUP")
    _, entry, size, flags = layout[cs-1]
    rows = ip + 5
    if (not flags & 0x100 or rows+20 > size or
            program[entry+ip:entry+rows+20] != b"\xeb\x17EP\x05" + b"\xff"*20):
        raise ValueError("Missing relocation table in start.asm")
    _, data, length, _ = layout[-1]
    # The marker and capacity are reserved in _DATA in start.asm.
    reservation = b"EP_CALLS" + b"\xff" * (480*4-8)
    table = program.index(reservation, data, data+length) - data
    heads = [0xffff]*5
    pointers = {}
    unit = alignment(program)
    out = bytearray(program[:layout[0][1]])
    for source, (at, pos, length, flags) in enumerate(layout, 1):
        out.extend(b"\0" * (-len(out) % unit))
        pack_into("<H", out, at, len(out)//unit)
        start = len(out)
        out.extend(program[pos:pos+length])
        if source == cs:
            row_pos = start + rows
        if source == 4:
            if length != unpack_from("<H", program, at+6)[0]:
                raise ValueError("Unexpected writable far storage")
            flags &= ~1
        if source == 5:
            for (dest, target), slot in pointers.items():
                pack_into("<HH", out, start+slot, target, heads[dest-1])
                heads[dest-1] = slot+2
        end = pos + length
        count = unpack_from("<H", program, end)[0] if flags & 0x100 else 0
        kept = []
        used = set()
        for j in range(count):
            record = end+2+j*8
            kind, mode, offset, dest, target = unpack_from("<BBHHH", program, record)
            if (kind, mode) not in ((2, 0), (3, 0), (3, 4)) or not 1 <= dest <= 5:
                raise ValueError("Unsupported ELKS relocation")
            width = 4 if kind == 3 else 2
            field = range(offset, offset+width)
            if offset+width > length or not used.isdisjoint(field):
                raise ValueError("Overlapping or out-of-range fixup")
            used.update(field)
            if source == 5 and offset < table+len(reservation) and offset+width > table:
                raise ValueError("Fixup overlaps the far call table")
            if source != 5:
                # Preserve pointer constants, including offsets whose high
                # byte happens to look like a MOV instruction.
                if kind == 2 and offset >= 2 and unpack_from("<H", program, pos+offset-2)[0] == target:
                    kept.append(program[record:record+8])
                    continue
                opcode = program[pos+offset-1] if offset else None
                if kind == 3 and opcode in (0x9a, 0xea):
                    if mode == 4:
                        target += unpack_from("<H", program, pos+offset)[0]
                    if dest == 5 or target >= layout[dest-1][2]:
                        raise ValueError("Invalid far branch")
                    slot = pointers.setdefault((dest,target), table+4*len(pointers))
                    if slot >= table+len(reservation):
                        raise ValueError("Far call table full")
                    # Indirect far CALL or JMP through DS and one padding byte.
                    branch = 0x1e if opcode == 0x9a else 0x2e
                    pack_into("<BBHB", out, start+offset-1, 0xff, branch, slot, 0x90)
                elif kind == 2 and dest == source and opcode in (0xb8, 0xb9, 0xba):
                    # MOV AX/CX/DX,segment -> MOV register,CS plus NOP.
                    pack_into("<BBB", out, start+offset-1, 0x8c, 0xc8+(opcode-0xb8), 0x90)
                elif (kind == 2 and dest == source and offset >= 3 and
                      program[pos+offset-3:pos+offset-1] == b"\xc7\x46"):
                    # MOV word [BP+disp8],segment -> MOV [BP+disp8],CS.
                    out[start+offset-3:start+offset-1] = b"\x8c\x4e"
                    out[start+offset:start+offset+2] = b"\x90\x90"
                else:
                    kept.append(program[record:record+8])
                continue
            if kind == 3:
                if mode == 4:
                    target += unpack_from("<H", out, start+offset)[0]
                pack_into("<H", out, start+offset, target & 0xffff)
                offset += 2
            pack_into("<H", out, start+offset, heads[dest-1])
            heads[dest-1] = offset
        if source == cs:
            for i in range(5):
                kept.append(pack("<BBHHH", 2, 0, rows+4*i, i+1, 0))
        if kept:
            out.extend(pack("<H", len(kept)))
            out.extend(b"".join(kept))
        else:
            flags &= ~0x100
        pack_into("<H", out, at+4, flags)
    for i, head in enumerate(heads):
        pack_into("<H", out, row_pos+4*i+2, head)
    return out


if __name__ == "__main__":
    if sys.argv[1] == "--far":
        pack_far(Path(sys.argv[2]))
    else:
        path = Path(sys.argv[1])
        path.write_bytes(chain_fixups(compact(path.read_bytes(), Path(sys.argv[2]).read_bytes())))
