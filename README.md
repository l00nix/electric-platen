> ⚠️ I’m developing this project with AI assistance out of personal interest. It may not fully align with the ELKS maintainer team’s architectural or development guidelines. Please use it at your own discretion. ⚠️

# Electric Platen for ELKS

This branch ports [ZeroBaud's Electric Platen](https://github.com/ZeroBaud/electric-platen) 0.6.4 to a native 8086 ELKS process. It runs directly on an 80×25 ANSI console or a monochrome CGA graphics screen without DOS or a window server.

![ELKS running the supplied LETTER.DOC in QEMU](elks/draft.png)

### Installation and status

The ELKS port is a development build. No stable EPT package has been released yet. For testing the **published nightly**, set `REPO=http://ept.8088retro.com` in `/etc/ept.cfg`. Test with a copy of your document in a writable MINIX or FAT directory.

```sh
man ep
ept install -n ep
ep letter.doc
```

An ELKS `man` with network lookup can fetch the manual from `http://ept.8088retro.com/man/ep` before installation. After installation it is available offline.

The last two rows show your position and paragraph style, then shortcuts or a message. Draft counts rows from the top of the visible text. Layout shows page and line numbers. A **+** means pagination is incomplete.

### Editing a document

- `ep` starts an untitled document. `ep letter.doc` opens a Word for DOS document and `ep notes.txt` edits plain text. Word for Windows and DOCX are unsupported.
- Text mode uses 20 lines. The PC console indicates formatting with color. Serial and Telnet terminals can show bold, italic, underline and strikeout together if they support ANSI styles. `ep -g letter.doc` uses 16 lines of 640×200 monochrome CGA on local `tty1`. Start in 80-column color text mode. The built-in font shows bold, italic and underline together. **Ctrl-Q** restores the console.
- **F1** shows keys. **Esc** or **F10** opens menus. **Ctrl-K** starts a selection. Move to extend it. **Ctrl-B**, **Ctrl-T** and **Ctrl-U** toggle bold, italic and underline. **Ctrl-E** opens the character grid. **Ctrl-S** saves. **Ctrl-W** saves under another name.
- **F2** switches between Draft and editable Layout. Both use fixed cells. **F4** opens Font, **F5** jumps to a page, section or note and **F6** edits a tab stop on the ruler. The menus include search and replace, paragraph formatting, columns, headers, tabs, borders, positioned text, style sheets, linked pictures, notes, bookmarks, an index and a table of contents.
- **Ctrl-P** previews the current edits. Use **PgUp/PgDn** to change pages and **Esc** to return. In CGA, **W** toggles between full page and page width. **+** and **-** zoom further. A **+** after the page count means more pages may follow. Text preview uses fixed-width printer spacing. CGA preview and PDF use the supplied PDF font measurements. Export PDF for the final layout.
- `ep -p letter.doc letter.pdf` exports a saved document. A `.prn` output produces paginated plain text. `ep -i book.doc index.doc` or `ep -t book.doc contents.doc` makes a copy with the requested list. These commands require unused output filenames. No command sends a job to a physical printer.

See [the ELKS manual](elks/ep.1) for details. The ELKS menus, key assignments and mouse controls differ from the desktop version. Press **Tab** in filename and bookmark prompts for a list. In Annotation, **Tab** chooses no stamp, date, time or both. The initials and stamp choice are remembered for the session. The Insert menu can place an index or contents list at the cursor or at the end. Choose page numbers and indentation there. Rebuilding a list updates it in place.

**F7** toggles the display of spaces, tabs, paragraph marks and hidden text together. **Edit → Draft view** lets you change these individually, choose printed line breaks, start in Layout or choose from the 23 built-in text color schemes. Some schemes look alike with the fixed PC palette. CGA graphics stay monochrome. Choices last for the session unless you select **Save choices now**, which writes a small `$HOME/epview.cfg`. Remove that file to reset saved choices.

For a Microsoft-compatible serial mouse, set `MOUSE_PORT` to a free port as described in the manual. Click a choice in a dialog to change it. On the ruler, click to place a left tab, drag a stop to move it, or drag it off to delete it. To find more occurrences of a short selection, press **Ctrl-F** then **Enter**.

![CGA Draft view of the supplied letter under ELKS in QEMU](elks/cga.png)

### Saving and recovery

Use lowercase 8.3 names on FAT. Use at most ten characters before the last dot and fourteen in all on MINIX. Keep linked `.sty`, `.pcx` and `.scr` files beside the DOC. Saving as text discards formatting.

Keep independent backups. Each successful replacement keeps the previous document as `.bak` on FAT or `.BAK` on MINIX. Editing a backup uses `.bk1` or `.BK1`. Files with the same stem can share a backup name. On FAT the editor stages the new file, reserves disk space and copies the original before replacing it. Allow room for two more copies of the new file, a backup, scratch space and free directory entries. Replacement is not atomic. After an interruption, check the backup and any `epsavNNN.tmp` files before saving again.

### Memory and build

The target is an expanded Amstrad PPC512. The editor uses one native 8086 executable, the ELKS C library and the ELKS segmented executable loader (`CONFIG_EXEC_OS2=y`). Open Watcom writes a 16-bit NE file. No DOS, OS/2 runtime, Nano-X or external font files are required.

The build needs about 256 KiB of available program memory, including several separate blocks of roughly 60 KiB. Fragmentation matters. If the shell reports insufficient memory while network services are active, try `env ep letter.doc` or `env ep -g letter.doc`. ELKS can release the shell's temporary data segment before loading the editor this way.

With only 512 KiB, save any shell work first. In QEMU with a BIOS limit of 512 KiB, no upper memory, one console login and network services off, these commands worked even when the commands above ran out of memory.

```sh
exec env ep letter.doc
exec env ep -g news.doc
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

The build compares two Open Watcom link modes. It retains short calls that reach their target without wrapping the 16-bit instruction pointer. This cuts loader work and avoids an incorrect jump observed in QEMU 11.1.

The executable is `build/elks/ep`. From a clean Git checkout, `make -f elks/Makefile ept` stages an isolated test catalogue in `build/ept/nightly`. Its only installed files are `/bin/ep` and one uncompressed `/lib/man1/ep.1`. The index uses the current Git revision and requires `md5sum`.

### Verification

`python3 tests/elks.py --help` describes the QEMU serial test. It uses a disposable copy of a bootable MINIX hard disk, the ELKS `mfs` utility and, for FAT tests, host mtools. Supply the image geometry if the BIOS needs it.

```sh
python3 tests/elks.py disk.img --edits 48
python3 tests/elks.py disk.img --fat 12 --edits 48
python3 tests/elks.py disk.img --fat 16 --edits 48
python3 tests/elks.py disk.img --fat 32 --edits 48
```

The test checks edits and the previous version on disk, bookmarks, annotations, preview, export, preferences and filename handling. Add `--tight` to a FAT run to test a save one sector short, then retry with that sector available. This also needs `cat` and `rm` on the boot image. Separately check graphics on the local console with `ep -g`. Try a mixed-format selection, switch to Layout, zoom in print preview and return to editing. Verify that Ctrl-Q restores text mode.

Original author ZeroBaud. See [NOTICE](NOTICE) and [COPYING](COPYING).

---

## Upstream DOS and desktop Linux editions

The remaining instructions and screenshots describe the upstream builds.

# Electric Platen

A full-screen word processor in the style of Word 5.5 for DOS. It opens and
saves Word for DOS (`.DOC`) documents and plain text.

![The screen: a newsletter in three columns, in Layout view](docs/pictures/layout.png)

**[User's manual](docs/manual.md)** · **[Example documents](demos/README.md)** · **[Changes](CHANGELOG.md)** · **[What is planned](https://github.com/users/ZeroBaud/projects/5)**

> Version 0.6.4. It doesn't print on paper yet, but it saves the pages as PDF.

## What it does

Do you have old Word for DOS files? Electric Platen opens, edits and saves Word 5.5 for DOS `.DOC` documents on Linux and on DOS.

- **Opens and saves Word for DOS documents** up to Word 5.5, with their formatting, footnotes, bookmarks and style sheets.
  Plain text files too.
- **Looks and works like Word 5.5:** pull-down menus, a ribbon with fonts and sizes, a ruler, dialog boxes and the mouse.
- **Shows the page as it will print** in Layout view, with columns, headers and frames in place, or one plain column in Draft view.
- **Formats** letters, paragraphs, tabs, borders, columns, margins, headers and footers.
- **Style sheets:** use Word's own `.STY` files, or make your own.
- **Inserts** footnotes, annotations, bookmarks, page numbers, pictures, whole files, an index and a table of contents.
- **Finds and replaces** text, and undoes as many steps as you like.
- **Handles long documents:** a book of 165 pages is no trouble on a PC with 384 KB of memory.
- **Shows the printed pages** in Print Preview, with real letters and pictures where the screen can, and **saves them as a PDF file.**

![The same newsletter in Print Preview, with its picture](docs/pictures/preview.png)

Still to come: printing on paper. Commands that aren't ready are grey in the menus.

## What you need

| System | Needs |
|---|---|
| MS-DOS | Any PC from the 8088 on, with 384 KB of memory. Real pages in Print Preview need a 386 and VGA. A mouse is optional. Copy `EP.EXE` and you are done; the folders `printers` and `fonts` beside it add more fonts and the pictures in Print Preview |
| Linux | A terminal of at least 80 columns by 25 rows. It works over SSH too. Print Preview shows real pages only in [some terminals](docs/manual.md#real-pages-in-a-linux-terminal), such as foot; others show them as text |
| Windows | Not ready yet |

### On old PCs

It runs on every PC from the 8088 on, and suits its looks to the graphics card. The same menu on three of them:

| VGA | CGA | Hercules |
|---|---|---|
| ![The File menu on a VGA card, in color](docs/pictures/vga.png) | ![The File menu on a CGA card, in its 16 fixed colors](docs/pictures/cga.png) | ![The File menu on a Hercules card, in green on black, with underlined shortcut letters](docs/pictures/hercules.png) |

- **8088 and 8086:** Draft view keeps up with your typing. Layout view works but is slow, and so is Print Preview of a long document.
- **CGA:** no "snow" while the screen changes.
- **MDA and Hercules:** shortcut letters are bright and underlined, and what is chosen stands on a light bar.
- **386 with VGA:** Print Preview shows real pages. Others show them as text.

On DOS it has been tried only in the DOSBox-X emulator so far, not on a real PC.
If you try it on one, please [tell us how it went](https://github.com/ZeroBaud/electric-platen/issues).

**Keep a copy of documents that matter to you.** Saving also keeps the previous version, with the ending `.BAK`.

## Get it

Download it from the [releases page](https://github.com/ZeroBaud/electric-platen/releases/latest):

- **DOS:** the file that ends in `-dos.zip`. Unpack it into a folder such as `C:\EP` and type `EP`.
- **Linux:** unpack the file for your computer anywhere and type `./ep` in its folder.

  | Computer | The file that ends in |
  |---|---|
  | PC (Intel or AMD, 64-bit) | `-linux-x86_64.tar.gz` |
  | Raspberry Pi 3 or later with a 64-bit system, other 64-bit ARM | `-linux-aarch64.tar.gz` |
  | Raspberry Pi 2 or later with a 32-bit system | `-linux-armhf.tar.gz` |

  On a Raspberry Pi, `getconf LONG_BIT` says whether the system has 64 or 32 bits. For a Pi 1 or the first Zero, build it yourself.

There is nothing to install. The manual and the example documents are included.

## Build it yourself

On Linux you need a C compiler, `make` and ncurses:

```
make
build/ep demos/NEWSLET.DOC
```

For DOS you also need [Open Watcom](https://github.com/open-watcom/open-watcom-v2) 2.0 in `/opt/watcom`:

```
make dos                # makes build/dos/EP.EXE
```

## First steps

Press **Alt** and a letter to open a menu, or **F10**. **Esc** goes back. The bottom line says what each command does.

| Keys | Do |
|---|---|
| Shift + arrows | Select text |
| Ctrl+B, Ctrl+U, Ctrl+T | Bold, underline, italic |
| Ctrl+X, Ctrl+C, Ctrl+V | Cut, copy, paste |
| Ctrl+Z, Ctrl+Y | Undo, redo |
| Ctrl+F, F3 | Search, find next |
| Ctrl+O, Ctrl+S, Ctrl+Q | Open, save, exit |

The [manual](docs/manual.md) has the rest, from a first letter to an index.

## Credits

Written by ZeroBaud with the help of AI coding assistants: Claude (Anthropic)
and Codex (OpenAI).

The letters in Print Preview are small versions of the [Liberation Fonts](https://github.com/liberationfonts/liberation-fonts),
under the SIL Open Font License 1.1 ([fonts/LICENSE.txt](fonts/LICENSE.txt)).

The MS-DOS program is built with [Open Watcom](https://github.com/open-watcom/open-watcom-v2) and contains
parts of its run-time library, copyright Open Watcom Contributors and Sybase, Inc., under the Sybase Open Watcom Public
License 1.0. Their source code is available there under that license. `NOTICE` has the details and must go along with `EP.EXE`.

Published palettes (intermediate shades are our own):

- [Dracula](https://github.com/dracula/dracula-theme): MIT.
- [Nord](https://github.com/nordtheme/nord): MIT.
- [Catppuccin](https://github.com/catppuccin/palette): MIT.
- [Gruvbox](https://github.com/morhetz/gruvbox): MIT.
- [One Dark (Atom)](https://github.com/atom/one-dark-syntax): MIT.
- [Solarized](https://github.com/altercation/solarized): MIT.
- [Tokyo Night](https://github.com/folke/tokyonight.nvim): Apache-2.0.

The app-inspired schemes are our own designs.

## License

GNU General Public License version 3 or later ([COPYING](COPYING)), with one
added term: the "Original author: ZeroBaud" credit in the About box must be
kept ([NOTICE](NOTICE)).

Electric Platen is not made by or connected with Microsoft and contains no
Microsoft code. Some tests use Microsoft's Word 5.5 sample documents, which
are not included: see [tests/samples/word55/README.md](tests/samples/word55/README.md).

## Contributing

Bug reports and tests on real DOS PCs are welcome: see [CONTRIBUTING.md](CONTRIBUTING.md).
[docs/design.md](docs/design.md) explains how the program works, and why. [AGENTS.md](AGENTS.md) has the rules for AI coding assistants.
