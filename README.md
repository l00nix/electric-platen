> ⚠️ I’m developing this project with AI assistance out of personal interest. It may not fully align with the ELKS maintainer team’s architectural or development guidelines. Please use it at your own discretion. ⚠️

# Electric Platen for ELKS

Electric Platen is a native 8086 word processor for ELKS. Edit Word for DOS documents and plain text on an 80×25 console, or switch to CGA or EGA graphics for visible bold, italic and underline. The port is based on ZeroBaud’s Electric Platen 0.6.4.

For the original DOS and desktop Linux editions, visit [ZeroBaud’s upstream repository](https://github.com/ZeroBaud/electric-platen).

![ELKS running the supplied LETTER.DOC in QEMU](elks/draft.png)

## Try the development build

**Nightly for testing.** The [8088retro nightly catalogue](http://ept.8088retro.com/nightly/index) carries `ep`. Track the submission to [ept-repo.com](http://ept-repo.com) in [EPT pull request #38](https://github.com/sammothxc/ept/pull/38).

With EPT 2.6 or newer, keep your primary repository first in `/etc/ept.cfg`. If you trust 8088retro, add its line below the primary, as shown here.

```text
REPO=http://ept-repo.com
REPO=http://ept.8088retro.com
```

Later repositories take precedence for packages other than EPT itself. Test in a writable directory with copies of your files.

```sh
ept install -n ep
man ep
ep
```

Read the [manual online](http://ept.8088retro.com/man/ep) before installing, or use `man ep` if your network manual lookup points to 8088retro. The package installs just `/bin/ep` and `/lib/man1/ep.1` (about 243 KiB combined). Allow about 263 KiB of available program memory and a kernel with `CONFIG_EXEC_OS2=y`. See [memory and build](#memory-and-build) for 512 KiB machines.

## Feature comparison

The comparison uses 0.6.4, the last upstream DOS release for pre-386 PCs. ✅ means working, 🟡 means partial or still awaiting hardware tests, and ❌ means unavailable.

| Feature | ELKS status |
|---|---|
| Word for DOS DOC and plain text | ✅ Open, edit, save and save as. Word for Windows DOC and DOCX are outside the supported formats. |
| Editing | ✅ Selection, cut, copy, paste, undo, redo, find, replace and word count. |
| Formatting and styles | ✅ Fonts, paragraphs, margins, tabs, borders, headers, footers and STY sheets. |
| Draft and editable Layout | ✅ F2 switches views. Layout shows page boundaries, columns and positioned frames. Both use fixed cells. |
| Document tools | ✅ Bookmarks, footnotes, annotations, index and table of contents. |
| Linked pictures | 🟡 PCX and SCR images in CGA and EGA Layout. Text mode shows placeholders. |
| Preview and export | ✅ Print preview, graphics zoom, PDF and paginated plain-text output. All nine sample PDFs matched the 0.6.4 reference files byte for byte. |
| Text mode and CGA | ✅ Text by default. Native 640×200 monochrome CGA with `-g` on local `tty1`. |
| EGA | 🟡 Native 640×350 color graphics with `-ega` on `tty1`. Tested in QEMU using VGA compatibility mode. Original EGA hardware still needs testing. |
| Menus and status bars | 🟡 Seven upstream menu headings, font and size lists, alignment and emphasis buttons, scroll bars and page-relative Draft status. Some dialogs, commands and shortcuts differ. |
| Display preferences | 🟡 23 text color schemes, formatting marks and saved view options. The PC palette limits the available colors. |
| Serial mouse | 🟡 Microsoft-compatible protocol implemented. Real mouse tests welcome. |
| MINIX and FAT saves | ✅ MINIX and FAT12/16/32 tested in QEMU. FAT12 also tested on a RAM disk on an expanded Amstrad PPC512. See [saving and recovery](#saving-and-recovery). |
| Direct printer output | ❌ Export to a file for printing elsewhere. |

[Upstream 0.6.5 and 0.7.0](https://github.com/ZeroBaud/electric-platen/blob/7420a15/CHANGELOG.md) added page-bottom footnotes and a searchable in-app manual. Those changes are still missing from ELKS. Use **F1** for keys and `man ep` for the manual.

![Previous build showing the newsletter in CGA Layout on the Amstrad PPC512](elks/layout.png)

## What’s next

- **CGA** — Improve small lettering and redraw speed on slow PCs. Check LCD contrast and snow on original CGA adapters.
- **EGA** — Check palette, mouse pointer and text-mode restoration on original cards, including 64 KiB EGA.
- **Interface** — Add command-specific menu hints and more view options. Measure Draft recount time on long documents on an 8088.
- **Hardware and files** — Test stock 512 KiB machines, serial mice, real FAT floppies and recovery after interrupted saves.
- **Printing** — Investigate direct output to period printers while keeping PDF and plain-text export available.

Please share hardware results, questions and feature requests in [Discussions](https://github.com/l00nix/electric-platen/discussions). Report reproducible bugs in [Issues](https://github.com/l00nix/electric-platen/issues). Include your machine, RAM, ELKS and `ep` versions, video adapter, filesystem and the steps you tried.

## Editing a document

The status bar shows page, line on the page, column, view, paragraph style and display mode. Draft counts rows while input is idle. **?** means the count is pending. Layout uses the sheet engine and shows **+** after a partial page total. Draft and Layout can differ, especially with columns. Use preview to check the printed page.

Choose **View → Ruler** to swap the document title for tab stops. **F6** also shows the ruler. Click the font and size fields for lists, or use **Format → Font** and **Format → Size**. The four alignment buttons select left, center, right and justified text. The right-hand scroll bar moves by line or screen. Drag its thumb to jump through the document. Wide pages show a horizontal bar in place of shortcuts. Click it to move along the current line.

- `ep` starts an untitled document. `ep letter.doc` opens a Word for DOS document and `ep notes.txt` edits plain text. Word for Windows and DOCX are unsupported.
- Text mode uses 20 lines. The PC console indicates formatting with color. Serial and Telnet terminals can show bold, italic, underline and strikeout together if they support ANSI styles. `ep -g letter.doc` uses 16 lines of 640×200 monochrome CGA on local `tty1`. `ep -ega letter.doc` uses 20 lines of 640×350 color EGA on the same console. Start in 80-column color text mode. The built-in font shows bold, italic and underline together. **Ctrl-Q** restores the console.
- **F1** shows keys. **Esc** or **F10** opens menus. **Ctrl-K** starts a selection. Move to extend it. **Ctrl-B**, **Ctrl-T** and **Ctrl-U** toggle bold, italic and underline. **Ctrl-E** opens the character grid. **Ctrl-S** saves. **Ctrl-W** saves under another name.
- **F2** switches between Draft and editable Layout. Both use fixed cells. **F4** opens Font, **F5** jumps to a page, section or note and **F6** edits a tab stop on the ruler. The menus include search and replace, paragraph formatting, columns, headers, tabs, borders, positioned text, style sheets, linked pictures, notes, bookmarks, an index and a table of contents.
- **Ctrl-P** previews the current edits. Use **PgUp/PgDn** to change pages and **Esc** to return. In graphics mode, **W** toggles between full page and page width. **+** and **-** zoom further. A **+** after the page count means more pages may follow. Text preview uses fixed-width printer spacing. Graphics preview and PDF use the supplied PDF font measurements. Export PDF for the final layout.
- `ep -p letter.doc letter.pdf` exports a saved document. A `.prn` output produces paginated plain text. `ep -i book.doc index.doc` or `ep -t book.doc contents.doc` makes a copy with the requested list. These commands require unused output filenames. No command sends a job to a physical printer.

See [the ELKS manual](elks/ep.1) for details. The ELKS menus, key assignments and mouse controls differ from the desktop version. Press **Tab** in filename and bookmark prompts for a list. In Annotation, **Tab** chooses no stamp, date, time or both. The initials and stamp choice are remembered for the session. The Insert menu can place an index or contents list at the cursor or at the end. Choose page numbers and indentation there. Rebuilding a list updates it in place.

**F7** toggles the display of spaces, tabs, paragraph marks and hidden text together. **View → Preferences** lets you change these individually, choose printed line breaks, start in Layout or choose from the 23 built-in text color schemes. Some schemes look alike with the fixed PC palette. CGA stays monochrome and EGA uses a fixed palette. Choices last for the session unless you select **Save choices now**, which writes a small `$HOME/epview.cfg`. Remove that file to reset saved choices.

For a Microsoft-compatible serial mouse, set `MOUSE_PORT` to a free port as described in the manual. Click a choice in a dialog to change it. On the ruler, click to place a left tab, drag a stop to move it, or drag it off to delete it. To find more occurrences of a short selection, press **Ctrl-F** then **Enter**.

![CGA Draft view of the supplied letter under ELKS in QEMU](elks/cga.png)

![EGA Draft view of the same letter under ELKS in QEMU](elks/ega.png)

## Saving and recovery

Use lowercase 8.3 names on FAT. Use at most ten characters before the last dot and fourteen in all on MINIX. Keep linked `.sty`, `.pcx` and `.scr` files beside the DOC. Saving as text discards formatting.

Keep independent backups. Each successful replacement keeps the previous document as `.bak` on FAT or `.BAK` on MINIX. Editing a backup uses `.bk1` or `.BK1`. Files with the same stem can share a backup name. On FAT the editor stages the new file, reserves disk space and copies the original before replacing it. Allow room for two more copies of the new file, a backup, scratch space and free directory entries. Replacement is not atomic. After an interruption, check the backup and any `epsavNNN.tmp` files before saving again.

## Memory and build

The target is an expanded Amstrad PPC512. The editor uses one native 8086 executable, the ELKS C library and the ELKS segmented executable loader (`CONFIG_EXEC_OS2=y`). Open Watcom writes a 16-bit NE file. No DOS, OS/2 runtime, Nano-X or external font files are required.

The tested build occupies 268,418 bytes before arguments and environment. Allow about 263 KiB of free program memory, in five blocks of approximately 64, 64, 58, 23 and 55 KiB. Leave space for arguments and environment variables. Fragmentation matters. If the shell reports insufficient memory while network services are active, try `env ep letter.doc` or `env ep -g letter.doc`. ELKS can release the shell's temporary data segment before loading the editor this way.

With only 512 KiB, save any shell work first. In QEMU with a BIOS limit of 512 KiB, no upper memory, one console login and network services off, these commands worked even when the commands above ran out of memory.

```sh
exec env ep letter.doc
exec env ep -g news.doc
exec env ep -ega letter.doc
```

Use one command per login. It replaces the shell to free memory, so quitting returns to login and a remote session will close. A stock physical PPC512 has not been tested.

Use a built [ELKS](https://github.com/ghaerr/elks) source tree, Open Watcom, a host C compiler, Python 3 and GNU Make. Tests used ELKS commit `e1469b64`. From the repository root on a Linux build host, set absolute paths and build the matching medium-model library.

```sh
export TOPDIR=/path/to/elks
export WATCOM=/path/to/watcom
export PATH="$WATCOM/binl64:$WATCOM/binl:$TOPDIR/elks/tools/bin:$TOPDIR/cross/bin:$PATH"
make -C "$TOPDIR/libc" -f watcom.mk MODEL=m
make -f elks/Makefile
```

On ELKS the preview routines share one real-mode segment with the far tables. Before linking, `elks/calls.py` sets the alignment and combine flags on the named preview segment in its Watcom object file. This keeps the third code block under 60 KiB so it fits beside the running network stack on the QEMU test image. The build checks that the loader can use all five segments.

The build compares two Open Watcom link modes. It retains short calls that reach their target without wrapping the 16-bit instruction pointer. This cuts loader work and avoids an incorrect jump observed in QEMU 11.1.

The executable is `build/elks/ep`. From a clean Git checkout, `make -f elks/Makefile ept` stages an isolated test catalogue in `build/ept/nightly`. Its only installed files are `/bin/ep` and one uncompressed `/lib/man1/ep.1`. The index uses the current Git revision and requires `md5sum`.

## Verification

`python3 tests/elks.py --help` describes the QEMU serial test. It uses a disposable copy of a bootable MINIX hard disk, the ELKS `mfs` utility and, for FAT tests, host mtools. Supply the image geometry if the BIOS needs it.

```sh
python3 tests/elks.py disk.img --edits 48
python3 tests/elks.py disk.img --fat 12 --edits 48
python3 tests/elks.py disk.img --fat 16 --edits 48
python3 tests/elks.py disk.img --fat 32 --edits 48
```

The test checks graphics refusal on serial lines, font and size lists, Draft pagination, edits and backups, bookmarks, annotations, preview, export, preferences and filename handling. Add `--tight` to a FAT run to test a save one sector short, then retry with that sector available. This also needs `cat` and `rm` on the boot image. Separately check the local console with `ep -g` and, on compatible hardware, `ep -ega`. Try a mixed-format selection, switch to Layout, zoom in print preview and return to editing. Verify that Ctrl-Q restores text mode.

Original author ZeroBaud. See [NOTICE](NOTICE) and [COPYING](COPYING).
