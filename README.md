> ⚠️ I’m developing this project with AI assistance out of personal interest. It may not fully align with the ELKS maintainer team’s architectural or development guidelines. Please use it at your own discretion. ⚠️

# Electric Platen for ELKS

Electric Platen is a native 8086 word processor for ELKS. Edit Word for DOS documents and plain text on an 80×25 console, or switch to CGA, EGA or VGA graphics for visible bold, italic and underline. The port is based on ZeroBaud’s Electric Platen 0.6.4.

For the original DOS and desktop Linux editions, visit [ZeroBaud’s upstream repository](https://github.com/ZeroBaud/electric-platen).

![ELKS running the supplied LETTER.DOC in QEMU](elks/draft.png)

## Try the development build

The ELKS command and package are now named `epwrite`. If you installed the earlier `ep` nightly, close the editor and run `ept remove ep` before installing `epwrite`. Documents and saved preferences use the same formats.

**Nightly for testing.** The [8088retro nightly catalogue](http://ept.8088retro.com/nightly/index) carries `epwrite`. Track the submission to [ept-repo.com](http://ept-repo.com) in [EPT pull request #38](https://github.com/sammothxc/ept/pull/38).

With EPT 2.6 or newer, keep your primary repository first in `/etc/ept.cfg`. If you trust 8088retro, add its line below the primary, as shown here.

```text
REPO=http://ept-repo.com
REPO=http://ept.8088retro.com
```

Later repositories take precedence for packages other than EPT itself. Test in a writable directory with copies of your files.

```sh
ept install -n epwrite
man epwrite
epwrite
```

Read the [manual online](http://ept.8088retro.com/man/epwrite) before installing, or use `man epwrite` if your network manual lookup points to 8088retro. The package installs just `/bin/epwrite` and `/lib/man1/epwrite.1` (about 246 KiB combined when built from this branch). This build requires a kernel with `CONFIG_EXEC_OS2=y` and 280 KiB of program memory plus space for arguments and environment variables. See [memory and build](#memory-and-build) for 512 KiB machines.

## Feature comparison

The baseline is ZeroBaud’s DOS version 0.6.4. The ELKS build also includes the [later page-bottom footnote changes](https://github.com/ZeroBaud/electric-platen/commit/7420a15) and its own viewer for the ELKS manual. ✅ means implemented, 🟡 marks a limitation or unverified hardware, and ❌ means unavailable.

| Feature | ELKS status |
|---|---|
| Word for DOS DOC and plain text | ✅ Open, edit, save and save as. The file window lists folders, files, sizes and dates. F2 changes the Open filter or Save As format. New bare names get the chosen extension. |
| Editing and search | ✅ Selection, cut, copy, paste, undo, redo, forward and backward search, replace and replace all. Search options have a separate window. |
| Formatting | ✅ Character and paragraph settings, margins, headers, footers, frames, border colors and shading. Set, move or remove multiple tabs in one undo step. |
| Style sheets | ✅ Attach, detach, apply, record, redefine and delete unused styles. Edit character, paragraph and section properties, keys and remarks. Save a new STY or confirm replacement of a shared one. |
| Draft and editable Layout | ✅ Ctrl-L switches views. Draft shows margins, spacing, rules and section labels. Layout shows page boundaries, columns and positioned frames. Both use fixed cells. |
| Menus and windows | 🟡 All seven headings, command hints, separators, checkmarks, dimmed commands, shadows, framed dialogs and buttons. Some commands use shorter forms or a sequence of prompts. |
| Ribbon and status | ✅ Font and size lists, alignment and emphasis controls, scroll bars, view, style, page, line and column. The ribbon identifies DOC or Text. The status bar adds TTY, CGA or EGA. |
| Preferences | ✅ Show or hide the ribbon, status bar, scroll bars, line and column numbers, marks and hidden text. Save the startup view and choose from 23 text schemes. Customize ink and paper, preview changes in text mode and reset individual items. |
| Navigation and document tools | ✅ Go To by Draft or printed page, section, footnote, annotation or paragraph. Bookmarks, breaks, index and table of contents. Word Count reports pages, paragraphs, words, letters with and without spaces, selection totals and note words. |
| Footnotes | ✅ Page-bottom or end-of-section placement in Layout, preview and PDF. Choose the placement in Format → Section. |
| Help | ✅ F1 shows keys. Help → Manual reads the installed `epwrite.1` a page at a time. Use **/** to search and **F3** for the next match. |
| Pictures | ✅ Insert all seven DOS link types. Keep proportions or set width and height separately. As on DOS, only PCX and SCR images render. Text mode uses placeholders. |
| Preview and export | ✅ Preview, graphics zoom, PDF progress and paginated plain text. All nine sample PDFs matched the later upstream engine byte for byte with matching inputs, filenames, linked pictures and style sheets. |
| Printer Setup | 🟡 Both bundled descriptions (PDF and TTY), font lists and line widths. Unknown font codes survive editing. No external printer description files. |
| Local printing | 🟡 File → Print sends confirmed plain text to a configured port. Tested with a file-backed serial port in QEMU. Real serial and parallel printers need testing. Printer-specific formatting is unavailable. |
| Text and CGA | ✅ Text by default. The HP 200LX uses a monochrome text palette unless you have saved preferences. Native 640×200 monochrome CGA with `-cga` (also `-g`) on local `tty1`. |
| EGA | 🟡 Native 640×350 color graphics with `-ega` on `tty1`. Tested with VGA compatibility in QEMU. Original EGA hardware still needs testing. |
| VGA | 🟡 640×480 with `-vga` in real mode or `-hwvga` in real or protected mode. Tested in QEMU. Physical VGA testing remains open. |
| Serial mouse | 🟡 Microsoft-compatible protocol implemented. Real mouse tests welcome. |
| MINIX and FAT saves | ✅ MINIX and FAT12/16/32 tested in QEMU. An earlier build also saved to a FAT12 RAM disk on an expanded Amstrad PPC512. See [saving and recovery](#saving-and-recovery). |
| Other file formats and spelling | ❌ No Word for Windows DOC, DOCX or spell checker. The DOS 0.6.4 Spelling item is disabled upstream. |

![The File menu and its command hint in ELKS text mode under QEMU](elks/file.png)

![Previous build showing the newsletter in CGA Layout on the Amstrad PPC512](elks/layout.png)

## What’s next

- **CGA** — Improve small lettering and redraw speed on slow PCs. Check LCD contrast and snow on original CGA adapters.
- **VGA** — Check direct mode and text font restoration on physical cards. Investigate programmable text fonts separately.
- **EGA** — Check palette, mouse pointer and text-mode restoration on original cards, including 64 KiB EGA.
- **Interface** — Combine search and replace controls and compare long-document redraw and recount times on an 8088.
- **Hardware and files** — Test stock 512 KiB machines, serial mice, real FAT floppies and recovery after interrupted saves.
- **Printing** — Verify serial and parallel output on period printers and investigate device-specific formatting.

Please share hardware results, questions and feature requests in [Discussions](https://github.com/l00nix/electric-platen/discussions). Report reproducible bugs in [Issues](https://github.com/l00nix/electric-platen/issues). Include your machine, RAM, ELKS and `epwrite` versions, video adapter, filesystem and the steps you tried.

## Editing a document

The status bar shows page, line on the page, column, view, paragraph style and display mode. Draft counts rows while input is idle. **?** means the count is pending. Layout uses the sheet engine and shows **+** after a partial page total. Draft and Layout can differ, especially with columns. Use preview to check the printed page.

Choose **View → Ruler** to swap the document title for tab stops. **F6** also shows the ruler. Click the font and size fields for lists, or use **Format → Font** and **Format → Size**. The four alignment buttons select left, center, right and justified text. The right-hand scroll bar moves by line or screen. Drag its thumb to jump through the document. Wide pages show a horizontal bar in place of shortcuts. Click it to move along the current line.

- `epwrite` starts an untitled document. `epwrite letter.doc` opens a Word for DOS document and `epwrite notes.txt` edits plain text. Word for Windows and DOCX are unsupported.
The display switch comes before the filename or `-p`. Use `-cga` for CGA. The shorter `-g` still works.

| Command | Display | Editing lines |
| --- | --- | --- |
| `epwrite -text letter.doc` | 80×25 text, also over serial or Telnet | 20 |
| `epwrite -cga letter.doc` | 640×200 monochrome CGA. `-g` is an alias. | 16 |
| `epwrite -ega letter.doc` | 640×350 color EGA | 20 |
| `epwrite -vga letter.doc` | 640×480 color VGA via BIOS | 20 |
| `epwrite -hwvga letter.doc` | 640×480 direct VGA, shown as H/W | 20 |

With no switch, `epwrite letter.doc` starts in text unless `MODE` is `CGA`, `EGA`, `VGA` or `HWVGA` and the mode is available. An explicit switch overrides `MODE`. If it cannot be used, EP reports an error. File output and conversion ignore `MODE`.

Graphics requires local `tty1` in 80-column color text. CGA, EGA and BIOS VGA require real mode. Direct VGA needs standard 80×25 color VGA text and works on both kernels. All graphics modes draw bold, italic and underline together. **Ctrl-Q** restores the console.

PC text mode indicates formatting with color. In real mode the HP 200LX selects a monochrome palette unless you saved preferences in `$HOME/epview.cfg`. Serial and Telnet terminals can show bold, italic, underline and strikeout together if they support ANSI styles.

- **F1** shows keys. **Esc** or **F10** opens menus. **F8** starts a selection. Move to extend it. **Ctrl-B**, **Ctrl-T** and **Ctrl-U** toggle bold, italic and underline. **Ctrl-E** opens the character grid. **Ctrl-S** saves. **Ctrl-W** saves under another name.
- **Ctrl-L** switches between Draft and editable Layout. **F2** opens Font, **F4** opens Size, **Ctrl-G** or **F5** jumps to a page, paragraph, section or note and **F6** edits a tab stop on the ruler. The menus include search and replace, paragraph formatting, columns, headers, tabs, borders, positioned text, style sheets, linked pictures, notes, bookmarks, an index and a table of contents.
- **Ctrl-P** previews the current edits. Use **PgUp/PgDn** to change pages and **Esc** to return. In graphics mode, **W** toggles between full page and page width. **+** and **-** zoom further. A **+** after the page count means more pages may follow. Text preview uses fixed-width printer spacing. Graphics preview and PDF use the supplied PDF font measurements. Export PDF for the final layout.
- `epwrite -p letter.doc letter.pdf` exports a saved document. A `.prn` output produces paginated plain text. `epwrite -i book.doc index.doc` or `epwrite -t book.doc contents.doc` makes a copy with the requested list. These commands require unused output filenames. These command-line options only write files or preview on screen.

**Go To** uses the active view. Enter a number for a page, `S2` for section two or `P2` for paragraph two. Footnotes and annotations share a counter that restarts each section. Enter `F1` for footnote one or `A3` for annotation three. Repeat to find the next matching mark, wrapping at the end.

**Format → Tabs** lets you stage several changes before applying them. Turn **Stage another** off for the last change and press Enter. Esc cancels the whole group. To edit a style, choose **Format → Define Styles → Change definition**, edit the properties, then choose **Done**.

In the Size list, type a point size such as `10.5` and press Enter. In the Font list, type the first letter of a font. For a selection with mixed formatting, Space cycles a checkbox from mixed to on, off and back to mixed. Leaving it mixed preserves the original formatting.

An unshifted cursor movement ends a regular selection such as Select All or a search match. F8 keeps extending the selection as you move. Press Esc to clear it.

**Other keys.** Ctrl-K toggles strikeout, Ctrl-D toggles double underline, Delete removes the next character and F9 inserts a page break. The DOS Replace key, Ctrl-H, can arrive as the same byte as Backspace on ELKS terminals. Use Ctrl-R for Replace. F8 also works on keyboards that do not send Shift with cursor keys.

**Printing.** File → Printer Setup selects TTY or PDF fonts and widths for editing. TTY uses fixed spacing. PDF supports printed line breaks. For direct plain text, configure a free printer port first and set `EP_PRINTER` to `/dev/lp` or `/dev/ttyS0` through `/dev/ttyS3`. File → Print asks for confirmation. Keep the console and mouse ports separate. Check the printer before retrying an interrupted job.

See [the ELKS manual](elks/epwrite.1) for details. **Tab** moves between the filename, files and folders in the file window or opens the bookmark list. In Annotation, **Tab** chooses no stamp, date, time or both. The initials and stamp choice are remembered for the session. The Insert menu can place an index or contents list at the cursor or at the end. Choose page numbers and indentation there. Rebuilding a list updates it in place.

**F7** toggles the display of spaces, tabs, paragraph marks and hidden text together. **View → Preferences** lets you change these individually, choose printed line breaks, start in Layout or choose from the 23 built-in text color schemes. Some schemes look alike with the fixed PC palette. CGA stays monochrome. EGA and VGA use fixed palettes. **Edit text colors** opens the PC palette. PgDn shows more items, including page and section breaks. Enter saves the colors to `$HOME/epview.cfg`. Esc cancels. Other settings last for the session unless you select **Save choices now**. Remove that file to reset saved choices.

For a Microsoft-compatible serial mouse, set `MOUSE_PORT` to a free port as described in the manual. Click a choice in a dialog to change it. On the ruler, click to place a left tab, drag a stop to move it, or drag it off to delete it. To find more occurrences of a short selection, press **Ctrl-F** then **Enter**.

![CGA Draft view of the supplied letter under ELKS in QEMU](elks/cga.png)

![EGA Draft view of the same letter under ELKS in QEMU](elks/ega.png)

## Saving and recovery

**Save As** adds `.doc` or `.txt` to a new bare filename before checking for an existing file. F2 switches formats. An explicit `.doc` or `.txt` selects that format. Other extensions keep the selected format. Enter a folder name to browse it.

Use lowercase 8.3 names on FAT. Use at most ten characters before the last dot and fourteen in all on MINIX. Keep linked `.sty`, `.pcx` and `.scr` files beside the DOC. Saving as text discards formatting.

Replacing a shared style sheet changes it for every document that uses it. Save to a new name to keep the original intact. Undo restores the in-memory attachment only. A replacement keeps the previous sheet as `.sbk` on FAT or `.SBK` on MINIX, separate from the document backup.

Keep independent backups. Each successful replacement keeps the previous document as `.bak` on FAT or `.BAK` on MINIX. Editing a backup uses `.bk1` or `.BK1`. Files with the same stem can share a backup name. On FAT the editor stages the new file, reserves disk space and copies the original before replacing it. Allow room for two more copies of the new file, a backup, scratch space and free directory entries. Replacement is not atomic. After an interruption, check the backup and any `epsavNNN.tmp` files before saving again.

## Memory and build

The editor uses one native 8086 executable, the ELKS C library and the ELKS segmented executable loader (`CONFIG_EXEC_OS2=y`). Open Watcom writes a 16-bit NE file. No DOS, OS/2 runtime, Nano-X or external font files are required.

The executable is 244,010 bytes on disk and requires 285,888 bytes before arguments and environment. Its 24 KiB heap and 5,632-byte stack fit in the main data segment. Allow about 280 KiB in five blocks of approximately 64, 64, 47, 45 and 61 KiB, plus space for arguments and environment variables. Fragmentation matters. If the shell reports insufficient memory while network services are active, try `env epwrite letter.doc` or `env epwrite -cga letter.doc`. ELKS can release the shell's temporary data segment before loading the editor this way.

On the HP 200LX, if memory is still fragmented with networking enabled, try `env env epwrite letter.doc` or `env env epwrite -cga letter.doc`. The second invocation of `env` can change which memory blocks are available to the loader. Never replace a shell running as process 1 with `exec`.

On a 512 KiB system with a login prompt, save any shell work first. In QEMU with a BIOS limit of 512 KiB, no upper memory, one console login and network services off, these commands worked even when the commands above ran out of memory.

```sh
exec env epwrite letter.doc
exec env epwrite -cga news.doc
exec env epwrite -ega letter.doc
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

The four readable code segments include the constant tables and fonts. All mutable caches live in the fifth segment with the heap and stack. The ELKS style lookup cache holds 64 answers. VGA keeps the same 25 rows of cached characters and colors as EGA. Direct VGA preserves the text font in off-screen video memory.

The build compares two Open Watcom link modes. It keeps short calls that reach their target without wrapping the 16-bit instruction pointer. This avoids an incorrect jump observed in QEMU 11.1. ELKS reads each relocation separately. To keep startup fast, `elks/calls.py` shares a pointer for calls to the same function. The kernel relocates code and `elks/start.asm` fills in pointers in writable memory before the C runtime starts.

On real-mode `tty1`, epwrite checks that the console uses the first video page and briefly locks it for a fast first draw. Some ELKS kernels restore the previous text page when the lock is released. If the console probe reappears, epwrite repaints through the terminal from its existing screen cache. Protected-mode text and remote terminals use escape sequences. Protected mode skips the video BIOS and HP ROM checks.

The executable is `build/elks/epwrite`. From a clean Git checkout, `make -f elks/Makefile ept` stages an isolated test catalogue in `build/ept/nightly`. Its only installed files are `/bin/epwrite` and one uncompressed `/lib/man1/epwrite.1`. The index uses the current Git revision and requires `md5sum`.

## Verification

With the text-page fix, the 512 KiB MartyPC setup below opened `letter.doc` in 9.74 seconds in text mode and 9.87 seconds with `-cga` on ELKS 0.9.2. At `8a906bd`, the same test took 9.67 and 9.90 seconds. On ELKS 0.9.3-dev (`80988d0`), which restores the old page, the corrected text screen took 13.39 seconds and CGA took 9.92 seconds. These are single runs with networking off, using `exec env epwrite` from a login shell.

To check the first text screen, start `epwrite letter.doc` on a populated `tty1` with `MODE` unset. Check the menu, document and status lines **before pressing a key**. Move down one line, toggle Layout twice with **Ctrl-L**, quit with **Ctrl-Q** and reopen with `epwrite -text letter.doc`. No shell text should show through. Run this on a kernel that restores text pages and one that leaves the screen in place. Serial tests alone miss this case. Compare the first screen in QEMU [before](elks/screens/tty-before.png) and [after](elks/screens/tty-after.png) the fix on ELKS 0.9.3-dev.

In QEMU, `-g` and `-cga` matched pixel for pixel. The same binary ran in protected mode with 4 MiB. Direct VGA matched real mode in Draft, Layout, fit-page and width preview and after returning to editing. The protected-mode test also saved and reopened an edit and exported a PDF.

At `2dca1f6` in MartyPC on a 4.77 MHz 8088 with 512 KiB and networking off, opening `letter.doc` from the hard disk image took 9.5 seconds in text mode and 9.7 seconds with `-g`. The same test at `3db9926` took 33.8 and 31.1 seconds. These times run from pressing Enter on the launch command until the editor waits for input. Physical drives may add extra delay. See the MartyPC captures of [text mode](elks/xt-text.png) and [CGA Draft](elks/xt-cga.png).

In paired QEMU tests against DOS 0.6.4, two edits to LETTER.DOC in Draft and Layout produced byte-identical DOC and BAK files on FAT12. We also compare selection movement, typed half-point sizes and mixed formatting. The Go To tests cover Draft and Layout page differences, section changes and mixed note numbering. Save As produced identical DOC, TXT and converted DOC files. Paired tests also matched staged tab changes and an edited Heading 1 style sheet. ELKS preserves filename case in links, which can make DOC bytes differ from DOS. Dialogs and keyboard handling differ on terminals. Only the two bundled printer descriptions are available.

In a separate QEMU console test with 512 KiB visible to ELKS, text, CGA and EGA opened documents, switched to Layout, saved changes and returned to login. FAT12, FAT16 and FAT32 retained byte-identical originals in their backups. FAT16 and FAT32 also exported the 116-page SHOPBOOK sample with its linked resources. These tests check memory fit and file contents. They do not measure 8088 speed.

On an HP 200LX with TCP/IP, Telnet and FTP running, we started EP from a temporary Telnet shell using `exec env env`. The normal binary ran over Telnet. A test build replayed keystrokes and captured the local text and CGA screens. Both modes restored 80×25 text and produced the same documents, backups and style sheet as Telnet. All nine text screens matched the manually configured monochrome palette with no preferences file present. These tests left the main console shell running as process 1.

`python3 tests/elks.py --help` describes the QEMU serial test. It uses a disposable copy of a bootable MINIX hard disk, the ELKS `mfs` utility and, for FAT tests, host mtools. Supply the image geometry if the BIOS needs it.

```sh
python3 tests/elks.py disk.img --edits 48
python3 tests/elks.py disk.img --fat 12 --edits 48
python3 tests/elks.py disk.img --fat 16 --edits 48
python3 tests/elks.py disk.img --fat 32 --edits 48
```

The test checks graphics refusal on serial lines, menu hints, manual search, file filtering, Save As conversions, style changes and backups, staged tabs, linked picture dimensions, word counts, font and size lists, Draft pagination, edits and backups, bookmarks, annotations, preview, export, preferences and filename handling. Add `--tight` to a FAT run to test a save one sector short, then retry with that sector available. This also needs `cat` and `rm` on the boot image. Separately check the local console with `epwrite -g` and, on compatible hardware, `epwrite -ega`. Try a mixed-format selection, switch to Layout, zoom in print preview and return to editing. Verify that Ctrl-Q restores text mode.

Original author ZeroBaud. See [NOTICE](NOTICE) and [COPYING](COPYING).
