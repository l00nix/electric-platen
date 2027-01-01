# Open Watcom medium model, native ELKS libc. Three code segments, a far
# read-only segment for tables and preview, and writable data, heap and stack.
HOSTCC ?= cc
WCC = owcc
EP = build/elks
CORE = font_lists document memory store formats word_open text_open scan utf8 codepage \
       properties paragraph_extras sections styles style_sheet style_lookup \
       hidden_text entries insert picture_file search word_count \
       edit word_save style_files lines pages paper_lines lists sheets print_pages \
       print_strokes picture_image pdf_file
CONSOLE = console mouse browse tools settings screen_cga keys paths attached \
          metrics proof output display mode vga-hwinit
OBJECTS = $(addprefix $(EP)/,$(addsuffix .obj,$(CORE) $(CONSOLE))) $(EP)/start.obj
HEADERS = $(wildcard src/*.h elks/*.h) elks/Makefile
# Limit inlining to small routines. Three near-64K code blocks would
# prevent loading on a fragmented console with ktcp running.
CFLAGS = -mcmodel=m -bnone -march=i86 -std=c99 -fsigned-char -msoft-float \
         -fno-stack-check -fnostdlib -Wc,-zm -Wc,-zev -Wc,-zls -Wc,-x -Wc,-wcd=303 \
         -Os -Wc,-oe=13 -D__ELKS__ -Ielks -Isrc -I$(EP) -I$(TOPDIR)/libc/include \
         -I$(TOPDIR)/elks/include -I$(TOPDIR)/libc/include/watcom
# A 24 KiB heap leaves room for the network stack on the HP 200LX.
# Keep the full stack for nested Layout and export operations.
LDFLAGS = -bos2 -s -Wl,option -Wl,dosseg -Wl,option -Wl,start=ep_start \
          -Wl,option -Wl,nodefaultlibs -Wl,option -Wl,stack=5632 \
          -Wl,option -Wl,heapsize=24576 -Wl,option -Wl,packcode=65520 \
          -Wl,option -Wl,eliminate -Wl,library -Wl,$(LIBC)
LIBC = $(TOPDIR)/libc/libcm.lib

.DELETE_ON_ERROR:
all: $(EP)/epwrite

$(EP):
	@mkdir -p $@

$(EP)/start.obj: elks/start.asm | $(EP)
	wasm -q -0 -fo=$@ $<

# Keep WLINK's short calls except those that wrap IP on a real 8086.
# QEMU 11.1 TCG can follow a wrapped call into the next 64 KiB.
$(EP)/epwrite: $(OBJECTS) $(LIBC) elks/calls.py
	$(WCC) $(LDFLAGS) -o $(EP)/short $(OBJECTS)
	$(WCC) $(LDFLAGS) -Wl,option -Wl,nofarcalls -Wl,option -Wl,map=$(EP)/epwrite.map -o $@ $(OBJECTS)
	python3 elks/calls.py $@ $(EP)/short
	rm -f $(EP)/short
	@os2dump $@ | awk '/Automatic data segment:/ { data = $$NF } \
	  /Dynamic heap size:|^Stack size:/ { extra += $$NF } \
	  /Minimum allocation:/ { size[++n] = $$NF } \
	  END { if (!data || n > 5 || n < data) exit 1; size[data] += extra; \
	    for (i=1; i<=n; ++i) { if (size[i] > 65520) exit 1; total += size[i] } \
	    print n, "ELKS segments,", total, "bytes before arguments and environment" }' \
	  || { echo "Check os2dump and the ELKS segment limits." >&2; exit 1; }

$(addprefix $(EP)/,$(addsuffix .obj,$(CORE))): $(EP)/%.obj: src/%.c $(HEADERS) | $(EP)
	$(WCC) -c $(CFLAGS) -o $@ $<
FAR_CODE = console proof settings browse attached tools
$(addprefix $(EP)/,$(addsuffix .obj,$(filter-out $(FAR_CODE),$(CONSOLE)))): $(EP)/%.obj: elks/%.c $(HEADERS) | $(EP)
	$(WCC) -c $(CFLAGS) -o $@ $<

# WLINK packs private, paragraph-aligned FAR_DATA segments together.
$(addprefix $(EP)/,$(addsuffix .obj,$(FAR_CODE))): $(EP)/%.obj: elks/%.c $(HEADERS) elks/calls.py | $(EP)
	$(WCC) -c $(CFLAGS) -o $@ $<
	python3 elks/calls.py --far $@

$(EP)/metrics.h: elks/metrics.py printers/pdf.epf | $(EP)
	python3 $^ > $@
$(EP)/metrics.obj: $(EP)/metrics.h

# Compute the upstream fixed-color choices on the build host.
$(EP)/palette.h: elks/palette.c src/colors.c src/color_math.c src/memory.c src/color_schemes.inc src/colors.h src/color_model.h | $(EP)
	$(HOSTCC) -std=c99 -Isrc -o $(EP)/palette $(filter %.c,$^)
	$(EP)/palette > $@
$(EP)/settings.obj: $(EP)/palette.h

# Stage a standalone EPT development catalogue for testing and mirror import.
.PHONY: ept
ept: build/elks/epwrite elks/epwrite.1
	@set -e; dir=build/ept/nightly; pkg=$$dir/pool/epwrite; \
	mkdir -p $$pkg/bin $$pkg/lib/man1; \
	install -m755 build/elks/epwrite $$pkg/bin/; install -m644 elks/epwrite.1 $$pkg/lib/man1/epwrite.1; \
	rev=$$(git rev-parse --short=7 HEAD); version=0.6.4-$$rev; echo $$version >$$pkg/VERSION; \
	echo 'epwrite Electric Platen - Word processor for ELKS' >$$dir/desc; \
	{ echo '#ept1'; for file in /bin/epwrite /lib/man1/epwrite.1; do \
		mode=755; test "$$file" != /lib/man1/epwrite.1 || mode=644; \
		sum=$$(md5sum "$$pkg$$file" | cut -d' ' -f1); \
		echo epwrite $$version $$sum $$(wc -c <"$$pkg$$file") $$mode $$file; \
	done; echo '#end'; } >$$dir/index
