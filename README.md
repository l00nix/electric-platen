> ⚠️ I’m developing this project with AI assistance out of personal interest. It may not fully align with the ELKS maintainer team’s architectural or development guidelines. Please use it at your own discretion. ⚠️

# Electric Platen for ELKS

This branch ports [ZeroBaud's Electric Platen](https://github.com/ZeroBaud/electric-platen) 0.6.4 to a native 8086 ELKS process. It runs directly on an 80×25 ANSI console or a monochrome CGA graphics screen without DOS or a window server.

![ELKS running the supplied LETTER.DOC in QEMU](elks/draft.png)

### Try the development build

Use the nightly channel on [the 8088retro EPT mirror](http://ept.8088retro.com/) with `REPO=http://ept.8088retro.com` in `/etc/ept.cfg`. Use a writable MINIX directory and test on copies. No stable package has been released.

```sh
ept install -n ep
ep letter.doc
```

Text mode is the default. For CGA graphics on the local console, run `ep -g letter.doc`.

**F10** or **Esc** opens the menus. **Ctrl-S** saves and **Ctrl-Q** quits. **Ctrl-K** starts a selection. Use the arrow keys to extend it. Try **Ctrl-B** for bold. See `man ep` for [the full key list](elks/ep.1).

- New `.doc` files use **Word for DOS** format. Use `.txt` for plain text. Keep a separate backup. Saving again replaces the previous `.BAK`. ELKS uses hard links for rename, so this build refuses to save on FAT.
- Draft uses fixed-width cells. Text mode highlights type styles with color. Use ASCII input. Hidden text is visible. Word for Windows, DOCX, graphical page preview, external style sheets, printing, PDF and mouse control are outside this first port.
- The editor uses the upstream piece table, undo history, formatting, Draft line breaking and file readers and writers. The compact ELKS interface replaces the desktop front end. It buffers 12 disk pages (6 KiB), uses a scratch file as edits accumulate and redraws changed cells.
- The target is an Amstrad PPC512 with the expanded memory configuration. A stock 512 KiB system has not been tested.

### Choose a display

- `ep letter.doc` opens 20 document lines in text mode, including over Telnet.
- `ep -g letter.doc` opens 16 document lines in 640×200 monochrome CGA mode. Start on the local ELKS console (`tty1`) in 80-column color text mode. The built-in font shows bold, italic and underline together. **Ctrl-Q** restores the text console.

Both modes edit the same file. The second row shows `DOC` for Word for DOS and `Text` for plain text. The display choice does not affect document formatting.

![CGA Draft view of the supplied letter under ELKS in QEMU](elks/cga.png)

### Build and verify

From the repository root, use a built [ELKS](https://github.com/ghaerr/elks) tree with its IA16 GCC and libc. The test build used ELKS commit `e1469b64`. Keep the ELKS tree path absolute.

```sh
export TOPDIR=/path/to/elks
export PATH="$TOPDIR/elks/tools/bin:$TOPDIR/cross/bin:$PATH"
make -f elks/Makefile
make -f elks/Makefile ept
```

The executable is `build/elks/ep`. The test catalogue under `build/ept/nightly` contains only the executable and one uncompressed manual as installable files. Run the packaging target from a clean Git checkout so the revision in its index identifies the source.

To check a build, open a new `trial.doc`, type a line with a bold word, save, exit and reopen. Add a character, save and quit. Reopen both `trial.doc` and `trial.BAK` to check that only the first contains the added character. Test more than 20 lines to exercise scrolling. In CGA mode, toggle Ctrl-B, Ctrl-T and Ctrl-U individually and together. Reopen in both modes and verify that Ctrl-Q restores the text console. The screenshot above shows the repository's `demos/LETTER.DOC` in ELKS 0.9.2 under QEMU.

Original author: ZeroBaud. See [NOTICE](NOTICE) and [COPYING](COPYING).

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
