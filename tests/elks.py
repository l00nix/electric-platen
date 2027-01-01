"""Boot a disposable ELKS disk, drive epwrite through a serial console and check files.

Requires a raw, bootable MINIX hard-disk image with a serial root login,
/bin/sh, sync, mount, umount and the usual device nodes. The image is
copied before use. Run with --help for options. Only FAT tests need mtools.
"""
import argparse
import os
from pathlib import Path
import random
import re
import shutil
import socket
import subprocess
import tempfile
import time

ROOT = Path(__file__).resolve().parents[1]
LOGIN = b"login: "
SHELL = b"# "
TITLE = b"  TTY"


def run(*args):
    return subprocess.check_output(args, stderr=subprocess.PIPE)


class Guest:
    """One fresh boot. Never pass the original disk to mfs or QEMU."""
    def __init__(self, args, folder):
        self.args = args
        self.folder = folder
        self.disk = folder / "test.img"
        self.fat = folder / "fat.img"
        self.console = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        self.console.settimeout(.25)
        self.proc = None
        self.pending = b""
        shutil.copyfile(args.image, self.disk)
        opts = folder / "bootopts"
        opts.write_text("##\nconsole=ttyS0,19200\n3\nne0=off\nbuf=16\nhma=kernel\n")
        self.fs("cp", opts, "/bootopts")
        if args.kernel:
            self.fs("cp", args.kernel, "/linux")
        copy = folder / "epwrite"
        shutil.copyfile(args.bin / "epwrite", copy)
        copy.chmod(0o755)
        self.fs("cp", copy, "/bin/epwrite")
        if b"man1" not in self.fs("ls", "/lib").split():
            self.fs("mkdir", "/lib/man1")
        self.fs("cp", ROOT / "elks/epwrite.1", "/lib/man1/epwrite.1")
        if args.fat:
            with self.fat.open("wb") as output:
                # Whole BIOS cylinders for hard disks. ELKS cannot reach
                # sectors in a partial last cylinder, even if FAT lists them.
                sectors = {12: 2880, 16: 32*16*63, 32: 130*16*63}[args.fat]
                output.truncate(sectors * 512)
            flags = {12: ["-f", "1440"], 16: ["-c", "1"], 32: ["-F", "-c", "1"]}
            self.mtools("mformat", *flags[args.fat], "::")
            with self.fat.open("rb") as f:
                if ("FAT%d" % args.fat).encode() not in f.read(512):
                    raise RuntimeError("Unexpected FAT type")
            self.mtools("mmd", "::docs")
            if args.fat == 12:
                self.pack_root()

    def pack_root(self):
        """Leave only two spare FAT12 root entries with plenty of data space."""
        with self.fat.open("rb") as f:
            entries = int.from_bytes(f.read(19)[17:19], "little")
        self.mtools("mcopy", ROOT / "demos/LETTER.DOC", "::trial.doc")
        blanks = []
        for index in range(entries-4):
            blank = self.folder / ("x%04d" % index)
            blank.touch()
            blanks.append(blank)
        self.mtools("mcopy", *blanks, "::")

    def fs(self, *args):
        return run(self.args.mfs, "-f", self.disk, *args)

    def mtools(self, tool, *args):
        return run(tool, "-i", self.fat, *args)

    def put(self, name, data):
        source = self.folder / "input"
        source.write_bytes(data)
        if self.args.fat:
            self.mtools("mcopy", source, "::docs/" + name)
        else:
            self.fs("cp", source, "/root/" + name)

    def get(self, name):
        if self.proc and self.proc.poll() is None:
            raise RuntimeError("Cannot inspect a mounted image")
        if self.args.fat:
            return self.mtools("mtype", "::docs/" + name)
        return self.fs("cat", "/root/" + name)

    def wait(self, marker, timeout=40):
        limit = time.monotonic() + timeout
        while marker not in self.pending and time.monotonic() < limit:
            try:
                data = self.console.recv(8192)
            except socket.timeout:
                continue
            if not data:
                break
            self.pending = self.pending[-16384:] + data
            if any(error in self.pending for error in
                   (b"KERNEL STACK OVERFLOW", b"Killed\r\n", b"Killed\n", b"Segmentation fault")):
                raise RuntimeError("Guest process stopped: %r" % self.pending[-350:])
        before, found, self.pending = self.pending.partition(marker)
        if not found:
            raise RuntimeError("Waiting for %r, got %r" % (marker, before[-350:]))
        return before

    def send(self, keys, marker=SHELL):
        self.console.sendall(keys)
        return self.wait(marker)

    def shell(self, text, marker=SHELL):
        # Let the serial console finish switching back to shell input.
        # QEMU may still drop the first byte after a busy FAT save.
        # The shell ignores a leading space. Login needs the exact name.
        time.sleep(.05)
        if text != "root":
            text = " " + text
        return self.send(text.encode("ascii") + b"\r", marker)

    def boot(self):
        port = str(self.folder / "tty")
        drive = "file=%s,if=none,id=disk0,format=raw" % self.disk
        device = "ide-hd,drive=disk0,bus=ide.0"
        if self.args.geometry:
            c, h, s = map(int, self.args.geometry.split(","))
            device += ",cyls=%d,heads=%d,secs=%d,bios-chs-trans=none" % (c, h, s)
        command = [self.args.qemu, "-machine", "isapc", "-cpu", "486", "-m", "8M",
                   "-display", "none", "-monitor", "none", "-net", "none", "-serial",
                   "unix:" + port + ",server=on,wait=off", "-drive", drive, "-device", device,
                   "-boot", "c", "-no-reboot"]
        if self.args.fat:
            interface = "if=floppy" if self.args.fat == 12 else "if=ide,index=1"
            self.device = "/dev/fd0" if self.args.fat == 12 else "/dev/hdb"
            command += ["-drive", "file=%s,format=raw,%s" % (self.fat, interface)]
        self.proc = subprocess.Popen(command, stdout=subprocess.DEVNULL)
        for _ in range(200):
            try:
                self.console.connect(port)
                break
            except (FileNotFoundError, ConnectionRefusedError):
                if self.proc.poll() is not None:
                    raise RuntimeError("QEMU stopped before boot")
                time.sleep(.05)
        self.wait(LOGIN)
        self.shell("root")
        if self.args.fat:
            self.shell("mkdir /fat")
            self.shell("mount -t msdos " + self.device + " /fat")
            self.shell("cd /fat/docs")
        else:
            self.shell("cd /root")
        if b"letter.doc" not in self.shell("ls"):
            raise RuntimeError("Test folder not mounted")

    def finish(self):
        self.shell("cd /")
        self.shell("sync")
        if self.args.fat:
            self.shell("umount " + self.device)

    def stop(self):
        self.console.close()
        if self.proc and self.proc.poll() is None:
            self.proc.terminate()
            self.proc.wait(timeout=10)


def interface(guest):
    """Reject graphics on serial lines and exercise Draft and both lists."""
    # Inherited graphics must leave serial editing and batch output usable.
    guest.shell("export MODE=HWVGA")
    guest.shell("epwrite -text letter.doc", TITLE)
    guest.send(b"\x11")
    for mode in ("-g", "-cga", "-ega", "-vga", "-hwvga"):
        assert b"tty1" in guest.shell("epwrite " + mode + " letter.doc")
    guest.shell("epwrite folio.doc", TITLE)
    guest.send(b"\x1bb", b"Helvetica")
    guest.send(b"\x1b[B\r\x1bd", b"72 pt")
    before = guest.send(b"\x1b[B\rone\x1bitwo\x13", b"Saved")
    # Draft may show '?' until input goes idle. Check the final update.
    if b"2 of 2" not in before:
        guest.wait(b"2 of 2")
    guest.send(b"\x11")
    opened = guest.shell("epwrite folio.doc", TITLE)
    assert b"Helvetica" in opened and b"Page break" in opened, opened[-400:]
    guest.send(b"\x11")


def destinations(guest):
    """Draft and Layout disagree on NEWSLET. Compare with DOS 0.6.4."""
    guest.shell("epwrite news.doc", b"Ctrl+F  Search")
    guest.send(b"\x072\r", b"2 of ")
    guest.send(b"\x071\r", b"Ctrl+F  Search")
    guest.send(b"\x0799\r", b"Went to the last page.")
    guest.send(b"\x0c", b"Ctrl+L  Draft")
    guest.send(b"\x072\r", b"Went to the last page.")
    guest.send(b"\x11")


def save_names(guest):
    """Normalize the output path before the overwrite and text-loss prompts."""
    guest.shell("epwrite", TITLE)
    guest.send(b"copy\x13copyqa\r", b"Saved")
    guest.send(b"\x17letter\r", b"Replace existing file?")
    guest.send(b"n\x17keep.raw\r", b"Saved")
    guest.send(b"\x17\x1bb", b"Text")
    guest.send(b"\x15plain\r", b"text loses")
    guest.send(b"y", b"Saved")
    guest.send(b"\x17again\r", b"Saved")
    guest.send(b"\x17back.doc\r", b"Saved")
    guest.send(b"\x11")


def staged_changes(guest):
    """Check atomic tab edits, picture sizes and explicit sheet replacement."""
    fmt = b"\x1bj" + b"\x1b[C"*4
    insert = b"\x1bj" + b"\x1b[C"*3
    guest.shell("epwrite stops.doc", TITLE)
    guest.send(b"one\ttwo\tthree\x13", b"Saved")
    guest.send(fmt+b"t1"+b"\t"*5+b" \r", b'1"')
    # The third word moves from column 16 to 26, with a nine-cell margin.
    guest.send(b"2\r", b"\x1b[4;35H")
    guest.send(b"\x1a", b"\x1b[4;25H")
    guest.send(b"\x19\x13", b"Saved")
    guest.send(fmt+b"t", b'Stops: 1" 2"')
    guest.send(b"3"+b"\t"*5+b" \r", b'3"')
    guest.send(b"\x1b\x11")
    guest.shell("epwrite photo.doc", TITLE)
    guest.send(b"photo\x13", b"Saved")
    guest.send(insert+b"pchart.scr\r", b'3.75"')
    guest.send(b"3\t", b'1.875"')
    guest.send(b"\t\t \t\t2\r\x13", b"Saved")
    guest.send(b"\x11")
    guest.shell("epwrite format.doc", TITLE)
    guest.send(b"sample"+fmt+b"a\r"+fmt+b"dc\x1b[B\rl\t \rdh9\rcustom\rformat.sty\r\x13", b"Saved")
    guest.send(fmt+b"dc\x1b[B\rd\rupdated\rformat.sty\r", b"Replace shared STY")
    guest.send(b"n"+fmt+b"dc\x1b[B\rd\rupdated\rformat.sty\r", b"Replace shared STY")
    guest.send(b"y"+fmt+b"l", b"updated")
    guest.send(b"\x1b\x11")


def selection_and_size(guest):
    """Typing after moving off a selection must preserve the rest of the DOC."""
    right = b"\x1b[C"
    guest.shell("epwrite moving.doc", TITLE)
    guest.send(b"one two\x01" + right + b"!\x13", b"Saved")
    guest.send(b"\x06one\r", b"F3 Next")
    guest.send(right + b"+\x13", b"Saved")
    guest.send(b"\x1b[H\x1bh" + right * 3 + b"ONE\x13", b"Saved")
    guest.send(b"\x11")
    guest.shell("epwrite sizes.doc", TITLE)
    guest.send(b"\x1bd10.5\r", b"Ctrl+F  Search")
    guest.send(b"small\x02bold\x01\x13", b"Saved")
    guest.send(b"\x1bj" + right*4 + b"c", b"[-] Bold")
    # Redrawing the checkbox sends only its changed middle cell.
    for state in (b"X", b" ", b"-"):
        guest.send(b" ", b"\x1b[5;17H\x1b[0;37;46;1m" + state)
    guest.send(b"\r\x11")
    opened = guest.shell("epwrite sizes.doc", TITLE)
    assert b"10.5 pt" in opened
    guest.send(b"\x11")


def dialogs(guest):
    """Check command hints, disabled printing, the browser and streamed help."""
    menu, right = b"\x1bj", b"\x1b[C"
    guest.shell("epwrite letter.doc", TITLE)
    guest.send(menu, b"Starts a new, empty document")
    guest.send(b"p", b"Set EP_PRINTER")
    guest.send(b"\x0f", b"Documents")
    guest.send(b"\x1bb", b"Word")
    guest.send(b"\x1b\x0c", b"Ctrl+L  Draft")
    counted = guest.send(menu + right*5 + b"w", b"Enter  Close")
    assert all(value in counted for value in (b"86", b"438", b"512", b"Paragraphs")), counted[-450:]
    guest.send(b"\r" + menu + right*6 + b"m", b"Electric Platen Manual")
    guest.send(b"/layout\r", b"Ctrl-L swaps Draft")
    guest.send(b"\x1b\x11")
    guest.shell("epwrite breaks.doc", TITLE)
    guest.send(b"first" + menu + right*3 + b"b", b"Column break")
    guest.send(b"psecond\x13", b"Saved")
    guest.send(menu + right*4 + b"r", b"Record Style")
    guest.send(b"p", b"Style key")
    guest.send(b"zz\rTrial\rtrial.sty\r\x13", b"Saved")
    guest.send(b"\x11")
    opened = guest.shell("epwrite breaks.doc", TITLE)
    assert b"Page break" in opened
    guest.send(menu + right*4 + b"l", b"Trial")
    guest.send(b"\x1b\x11")


def smoke(guest):
    """Edit a Word file, then check the backup and both output formats."""
    opened = guest.shell("epwrite letter.doc", b"Ctrl+F  Search")
    assert b"Page 1 of " in opened and b"Style" in opened and b"F1  Keys" in opened, opened[-400:]
    guest.send(b"Added \x13", b"Saved")
    opened = guest.send(b"\x0c", b"Ctrl+L  Draft")
    assert b"Layout" in opened, opened[-400:]
    guest.send(b"Preview\x10", b"Print Preview")
    # Returning from preview repaints even unchanged status digits.
    opened = guest.send(b"q", b"Ctrl+L  Draft")
    assert b"Layout" in opened and b"Line 1 " in opened, opened[-400:]
    guest.send(b"\x1a\x11")
    for ext in ("pdf", "prn"):
        result = guest.shell("epwrite -p letter.doc out." + ext)
        assert b"saved." in result, result
        assert b"Choose a new" in guest.shell("epwrite -p letter.doc out." + ext)
    guest.shell("epwrite new.doc", TITLE)
    guest.send(b"cat dog CAT\rhello\x13", b"Saved")
    guest.send(b"\x06cat\r", b"F3 Next")
    guest.send(b"\x12cat\rlion\ry\x13", b"Saved")
    guest.send(b"\x1a\x13", b"Saved")
    guest.send(b"\x19\x13", b"Saved")
    guest.send(b"\x11")
    if guest.args.fat == 12:
        guest.shell("epwrite /fat/trial.doc", TITLE)
        guest.send(b"x\x13", b"disk")
        guest.send(b"\x11n")
    if guest.args.fat:
        guest.shell("epwrite letterxxx.doc", TITLE)
        guest.send(b"wrong\x13", b"8.3")
        guest.send(b"\x11n")


def check_pdf_offsets(guest):
    """Verify every object after the PDF index grows beyond the screen cache."""
    pdf = guest.get("pages.pdf")
    start = int(pdf.rsplit(b"startxref", 1)[1].split()[0])
    lines = pdf[start:].splitlines()
    assert lines[0] == b"xref"
    count = int(lines[1].split()[1])
    assert count > 400
    for number in range(1, count):
        offset = int(lines[number+2].split()[0])
        assert pdf.startswith(b"%d 0 obj" % number, offset), (number, offset)


def check_smoke(guest):
    backup = "bak" if guest.args.fat else "BAK"
    assert guest.get("letter." + backup) == (ROOT / "demos/LETTER.DOC").read_bytes()
    assert guest.get("letter.doc")[128:].startswith(b"Added ")
    assert guest.get("new.doc")[128:].startswith(b"lion dog CAT")
    assert guest.get("new." + backup)[128:].startswith(b"cat dog CAT")
    if guest.args.fat == 12:
        assert guest.mtools("mtype", "::trial.doc") == (ROOT / "demos/LETTER.DOC").read_bytes()
        assert b"EPSAV" not in guest.mtools("mdir", "::")
    pdf = guest.get("out.pdf")
    assert pdf.startswith(b"%PDF") and pdf.rstrip().endswith(b"%%EOF")
    prn = guest.get("out.prn")
    assert b"Added " in prn and prn.endswith(b"\f")


def word_text(guest, name):
    """The Word for DOS header gives the end of the text before formatting."""
    data = guest.get(name)
    end = int.from_bytes(data[14:18], "little")
    assert 128 <= end <= len(data), (name, end)
    return data[128:end]


def text_features(guest):
    """Reopen a styled word, edit around hidden letters and check UTF-8."""
    menu, right, down = b"\x1bj", b"\x1b[C", b"\x1b[B"
    hide = menu + right*4 + b"c" + b"\t"*10 + b" \r"
    toggle = menu + right*2 + b"e" + b"\t"*4 + b" \r"
    guest.shell("epwrite format.doc", TITLE)
    guest.send(b"\x02\x14\x15Together\x01\x0b\x1bh\x13", b"Saved")
    guest.send(b"\x11")
    opened = guest.shell("epwrite format.doc", TITLE)
    assert b"\x1b[0;37;44;1;3;4;9mTogether" in opened
    guest.send(b"\x11")
    guest.shell("epwrite hidden.doc", TITLE)
    guest.send(b"ABCDEsecretFGHIJ\x13", b"Saved")
    guest.send(b"\x1b[H" + right*5 + b"\x1bh" + right*6 + hide + b"\x1bh\x13", b"Saved")
    guest.send(toggle + b"\x06secret\r", b"Text not found")
    guest.send(b"\x1b[H" + right*5 + b"\x08\x13", b"Saved")
    guest.send(b"\x1a\x1b[H" + right*5 + b"\x1b[3~\x13", b"Saved")
    guest.send(b"\x11")
    guest.shell("epwrite accents.doc", TITLE)
    guest.send("café £ ß ".encode() + b"\x05130\r\x13", b"Saved")
    guest.send(b"\x12" + "café\rété\ry".encode() + b"\x13", b"Saved")
    guest.send("☃".encode(), b"unavailable")
    guest.send(b"\x11")

    add = menu + right*3 + b"m"
    jump = menu + right + b"b\t"
    guest.shell("epwrite marks.doc", TITLE)
    guest.send(b"First\rSecond\x07P1\r" + add + b"start\r\x07P2\r" + add + b"finish\r\x13", b"Saved")
    guest.send(b"\x07P1\r" + jump, b"Bookmarks")
    guest.send(down + b"\rJumped \x13", b"Saved")
    guest.send(jump, b"Bookmarks")
    guest.send(b"\x1b\x1a\x13", b"Saved")
    guest.send(b"\x11")


def annotations(guest):
    """Tab cycles through stamp choices. A second note inherits the first."""
    menu = b"\x1bj" + b"\x1b[C"*3 + b"a"
    guest.shell("epwrite stamp.doc", TITLE)
    guest.send(b"First" + menu + b"AB\t\t\t\rRecord one" + menu + b"\x13", b"Saved")
    guest.send(b"Second" + menu + b"\rRecord two" + menu + b"\x13", b"Saved")
    guest.send(b"Third" + menu + b"\x15\t\rNo stamp" + menu + b"\x13", b"Saved")
    guest.send(b"\x11")


def ruler_and_contents(guest):
    """Move an existing stop and renew a list with page numbers turned off."""
    right, insert = b"\x1b[C", b"\x1bj" + b"\x1b[C"*3
    heading = insert + b"h"
    contents = insert + b"c"
    guest.shell("epwrite lists.doc", TITLE)
    guest.send(b"\x1bf", b"Tab Pick")
    guest.send(right*9 + b"r\r\x1b[17~\t" + right*3 + b"d\r", b"D")
    guest.send(b"Chapter one\rBody\x13", b"Saved")
    guest.send(b"\x11")
    opened = guest.shell("epwrite lists.doc", TITLE)
    opened += guest.send(b"\x1bj" + right*2 + b"r", b"2----+")
    assert b"1--D-+" in re.sub(rb"\x1b\[[0-9;]*m", b"", opened), opened[-400:]
    guest.send(heading + b"1\r", b".c.")
    guest.send(contents, b"At cursor")
    guest.send(b"\r\x13", b"Saved")
    guest.send(contents, b"Right, dotted")
    guest.send(right*2 + b"\r\x13", b"Saved")
    guest.send(b"\x11")


def tight_disk(args):
    """Use the last free sectors without relying on a particular FAT layout."""
    original = b"abcdefghijklmnopqrstuvwxyz \n"*91 + b"last line.\n"
    assert len(original) == 2559
    with tempfile.TemporaryDirectory(prefix="epwrite-") as tmp:
        guest = Guest(args, Path(tmp))
        guest.put("letter.doc", b"ready")
        guest.put("small.txt", original)
        guest.put("small.bak", b"B"*513)
        guest.put("space", bytes(12*512))
        guest.put("extra", bytes(512))
        # Leave a one-cluster file at the end. Some mtools releases
        # reject chains that contain a link to the last valid cluster.
        listing = subprocess.check_output(["mdir", "-i", guest.fat, "::docs"],
                                          env=dict(os.environ, LC_ALL="C"))
        free = int(bytes(c for c in listing.strip().splitlines()[-1] if 48 <= c <= 57))
        filler = Path(tmp) / "filler"
        with filler.open("wb") as f:
            f.truncate(free-512)
        guest.mtools("mcopy", filler, "::docs/filler")
        guest.put("last", bytes(512))
        guest.mtools("mdel", "::docs/space")
        try:
            guest.boot()
            guest.shell("export TEMP=/root")
            guest.shell("epwrite small.txt", TITLE)
            guest.send(b"X\x13", b"disk may be full")
            guest.send(b"\x11n")
            guest.shell("cat small.bak >/root/kept")
            guest.shell("rm extra")
            # Five sectors each for the new file and reserve, plus
            # three more to grow the two-sector backup to five.
            guest.shell("epwrite small.txt", TITLE)
            guest.send(b"Y\x13", b"Saved")
            guest.send(b"\x11")
            guest.finish()
        finally:
            guest.stop()
        assert guest.fs("cat", "/root/kept") == b"B"*513
        assert guest.get("small.bak") == original
        assert guest.get("small.txt") == b"Y"+original
        assert b"EPSAV" not in guest.mtools("mdir", "::docs").upper()


def mixed_edits(guest, seed, steps):
    """One continuous DOC session with a growing undo history and formatting."""
    rng = random.Random(seed)
    lines = [("Row %02d with several words for editing." % n).encode() for n in range(32)]
    guest.shell("epwrite mix.doc", TITLE)
    for line in lines:
        guest.send(line + b"\r\x13", b"Saved")
    for n in range(steps):
        old = lines.copy()
        i = rng.randrange(len(lines))
        at = b"\x07P%d\r" % (i+1)
        prefix = b"%04d " % n
        if n % 6 == 1:
            # Cut two letters and paste after the third.
            edit = b"\x1bh\x1b[C\x1b[C\x18\x1b[C\x16"
            lines[i] = lines[i][2:3] + lines[i][:2] + lines[i][3:]
        elif n % 6 == 2:
            edit = b"\x1b[2~" + prefix + b"\x1b[2~"
            lines[i] = prefix + lines[i][len(prefix):]
        elif n % 6 == 3:
            edit = b"\x1bh\x1b[C\x1b[C\x03\x07P%d\r\x1b[D\x16" % (i+2)
            lines[i] += lines[i][:2]
        elif n % 6 == 4:
            edit = b"\x1b[3~\x1a\x19"
            lines[i] = lines[i][1:]
        else:
            effect = rng.choice((b"\x02", b"\x14", b"\x15"))
            edit = effect + prefix + effect
            lines[i] = prefix + lines[i]
        guest.send(at + edit + b"\x13", b"Saved")
        if n % 12 == 5:
            guest.send(b"\x0c", b"Layout")
            guest.send(b"\x10", b"Print Preview")
            guest.send(b"q", b"Layout")
            guest.send(b"\x0c", b"Draft")
    guest.send(b"\x11")
    guest.shell("epwrite mix.doc", TITLE)
    guest.send(b"\x11")
    return [b"\r\n".join(rows) + b"\r\n" for rows in (lines, old)]


def originals(seed, count):
    """Cross store pages, sector boundaries and the capacity of the page cache."""
    rng = random.Random(seed)
    data = {}
    for n in range(count):
        width = rng.randint(10, 67)
        size = rng.choice((511, 512, 513, 1023, 1024, 4097, 8193, 16385, 32769, 65537))
        eol = rng.choice((b"\r\n", b"\n"))
        line = bytes(rng.randrange(97, 123) for _ in range(width))
        data["f%03d" % n] = b"".join(str(i).encode() + b" " + line + eol for i in range(size // width))
    return data


def exercise(guest, data, seed, saves):
    """Save across changes, including undo after save. Preserve the line ending."""
    rng = random.Random(seed)
    expected = {}
    backup = "bak" if guest.args.fat else "BAK"
    for base, original in data.items():
        name = base + ".txt"
        guest.shell("epwrite " + name, TITLE)
        content = original
        lines = original.count(b"\n")
        for step in range(saves):
            prefix = ("%06d-" % rng.randrange(1000000)).encode()
            before = content
            paragraph = rng.choice((1, lines, rng.randint(1, lines)))
            at = 0
            for _ in range(paragraph-1):
                at = before.index(b"\n", at) + 1
            move = b"\x07P" + str(paragraph).encode() + b"\r"
            guest.send(move + prefix + b"\x13", b"Saved")
            content = before[:at] + prefix + before[at:]
            previous = before
            if step % 3 == 0:
                guest.send(b"\x1a\x13", b"Saved")
                guest.send(b"\x19\x13", b"Saved")
        guest.send(b"\x11")
        expected[name] = content
        expected[base + "." + backup] = previous
    return expected


def preferences(guest):
    """Search from a selection, then save and reload display preferences."""
    guest.shell("export HOME=" + ("/fat/docs" if guest.args.fat else "/root"))
    guest.shell("epwrite look.doc", TITLE)
    guest.send(b"alpha beta alpha\x13", b"Saved")
    select = b"\x1b[H\x1bh" + b"\x1b[C"*5
    guest.send(select + b"\x06\r", b"F3 Next")
    guest.send(b"omega\x13", b"Saved")
    guest.send(b"\x11")
    guest.shell("epwrite look.doc", TITLE)
    guest.send(b"\x1bj" + b"\x1b[C"*2 + b"e", b"Text colors")
    # Spaces, Amber, start in Layout, save preferences now.
    guest.send(b" " + b"\t"*5 + b"    \t " + b"\t"*6 + b" \r", b"Saved preferences.")
    guest.send(b"\x11")
    opened = guest.shell("epwrite look.doc", TITLE)
    assert b"Layout" in opened and b"alpha.beta.omega" in opened, opened[:600]
    guest.send(b"\x1bg\x1b[18~\x11")
    # Changing printer descriptions must preserve unknown stored codes.
    guest.shell("epwrite folio.doc", TITLE)
    guest.send(b"\x1bju \t\t \r", b"Printer fonts: TTY")
    guest.send(b"\x11")
    reopened = guest.shell("epwrite folio.doc", TITLE)
    assert b"Unknown 8" in reopened
    guest.send(b"\x1bb", b"Fixed 10 cpi")
    guest.send(b"\x1b\x1bj" + b"\x1b[C"*2 + b"e", b"Edit text colors")
    guest.send(b"\t"*12 + b" \t \r", b"Enter Save  Esc Cancel")
    # Amber uses a black background. Black ink cannot be accepted.
    guest.send(b"a\r", b"Same colors.")
    guest.send(b"r\x1b[C \r", b"Saved preferences.")
    guest.send(b"\x11")
    guest.shell("epwrite folio.doc", TITLE)
    guest.send(b"\x1bj" + b"\x1b[C"*2 + b"e" + b"\t"*11 + b" \t\t \r", b"Enter Save  Esc Cancel")
    # Color OK must not commit the unsaved line number change above.
    guest.send(b"\x1b[Bs\r", b"Saved preferences.")
    guest.send(b"\x11")


def test(args, seed):
    with tempfile.TemporaryDirectory(prefix="epwrite-") as tmp:
        guest = Guest(args, Path(tmp))
        data = originals(seed, args.files)
        guest.put("pages.txt", b"Page\f" * 139 + b"End")
        guest.put("letter.doc", (ROOT / "demos/LETTER.DOC").read_bytes())
        guest.put("news.doc", (ROOT / "demos/NEWSLET.DOC").read_bytes())
        guest.put("chart.scr", (ROOT / "demos/CHART.SCR").read_bytes())
        for name, content in data.items():
            guest.put(name + ".txt", content)
        try:
            guest.boot()
            interface(guest)
            destinations(guest)
            save_names(guest)
            staged_changes(guest)
            dialogs(guest)
            selection_and_size(guest)
            smoke(guest)
            assert b"PDF saved." in guest.shell("epwrite -p pages.txt pages.pdf")
            text_features(guest)
            annotations(guest)
            ruler_and_contents(guest)
            if args.edits:
                mixed = mixed_edits(guest, seed, args.edits)
            expected = exercise(guest, data, seed, args.saves)
            preferences(guest)
            guest.finish()
        finally:
            guest.stop()
        check_smoke(guest)
        check_pdf_offsets(guest)
        cfg = guest.get("epview.cfg")
        assert len(cfg) == 34 and cfg[:4] == b"EPV2" and cfg[10] & 64 and cfg[11] == 1
        assert cfg[13] == 128 and not cfg[10] & 32
        assert word_text(guest, "copyqa.doc") == b"copy"
        assert guest.get("copyqa.doc") == guest.get("keep.raw")
        assert guest.get("plain.txt") == guest.get("again.txt") == b"copy\r\n"
        assert word_text(guest, "back.doc") == b"copy"
        assert b'chart.scr;3";2";Capture' in word_text(guest, "photo.doc")
        assert b"updated" in guest.get("format.sty")
        assert b"custom" in guest.get("format." + ("sbk" if args.fat else "SBK"))
        assert word_text(guest, "moving.doc") == b"ONE +two!"
        assert word_text(guest, "sizes.doc") == b"smallbold"
        assert word_text(guest, "look.doc") == b"alpha beta omega"
        backup = "bak" if args.fat else "BAK"
        assert word_text(guest, "marks.doc") == b"First\r\nSecond"
        assert word_text(guest, "marks." + backup) == b"First\r\nJumped Second"
        assert word_text(guest, "hidden.doc") == b"ABCDEsecretGHIJ"
        assert word_text(guest, "hidden." + backup) == b"ABCDsecretFGHIJ"
        assert word_text(guest, "accents.doc") == "été £ ß é".encode("cp437")
        notes = word_text(guest, "stamp.doc")
        stamp = rb"\x04AB, \d+/\d+/\d+, \d+:\d\d [AP]M Record "
        assert re.findall(stamp + rb"(\w+)", notes) == [b"one", b"two"], notes
        assert notes.endswith(b"\x04 No stamp\r\n")
        contents = word_text(guest, "lists.doc")
        assert contents.count(b".Begin Table C.") == 1
        assert b"Chapter one\r\n.End Table C." in contents
        assert b"Chapter one\t1" in word_text(guest, "lists." + backup)
        if args.edits:
            for name, expected_text in zip(("mix.doc", "mix." + backup), mixed):
                actual = word_text(guest, name)
                assert actual == expected_text, (name, len(actual), len(expected_text),
                    next(((a,b) for a,b in zip(actual.splitlines(),expected_text.splitlines()) if a!=b), None))
        for name, content in expected.items():
            actual = guest.get(name)
            assert actual == content, (seed, name, len(content), len(actual), actual[:80])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("image", type=Path, help="Raw MINIX boot image, copied before use")
    parser.add_argument("--bin", type=Path, default=ROOT / "build/elks")
    parser.add_argument("--kernel", type=Path, help="Optional replacement /linux in the test copy")
    parser.add_argument("--mfs", default="mfs")
    parser.add_argument("--qemu", default="qemu-system-i386")
    parser.add_argument("--geometry", help="Optional BIOS cylinders,heads,sectors")
    parser.add_argument("--fat", type=int, choices=(12, 16, 32))
    parser.add_argument("--tight", action="store_true", help="Also test FAT saves one sector short and exactly full")
    parser.add_argument("--files", type=int, default=2)
    parser.add_argument("--saves", type=int, default=4)
    parser.add_argument("--edits", type=int, default=0, help="Additional mixed edits in one DOC session")
    parser.add_argument("--rounds", type=int, default=1)
    parser.add_argument("--seed", type=int, default=1)
    args = parser.parse_args()
    if min(args.saves, args.rounds) < 1 or min(args.edits, args.files) < 0:
        parser.error("Choose positive rounds and saves, and nonnegative file and edit counts")
    if args.tight:
        if not args.fat:
            parser.error("--tight needs a FAT volume")
        tight_disk(args)
        print("Passed FAT%d low-space test" % args.fat, flush=True)
    for seed in range(args.seed, args.seed + args.rounds):
        now = time.monotonic()
        test(args, seed)
        print("Passed", "FAT%d" % args.fat if args.fat else "MINIX",
              "seed", seed, "in %.1fs" % (time.monotonic() - now), flush=True)
