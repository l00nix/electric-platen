CC = ia16-elf-gcc
CORE = document edit memory store formats word_open word_save text_open scan utf8 codepage properties paragraph_extras sections styles style_lookup hidden_text style_files lines paper_lines screen_lines printer
CFLAGS = -Os -std=gnu99 -Wall -Wextra -march=i8086 -mtune=i8086 -melks-libc -mcmodel=medium -Isrc -ffunction-sections -fdata-sections -fstack-usage
OBJ = $(addprefix build/elks/,$(addsuffix .o,$(CORE))) build/elks/console.o build/elks/screen_cga.o
build/elks/ep: $(OBJ)
	$(CC) $(CFLAGS) -maout-stack=8192 -maout-heap=28672 -Wl,--gc-sections,-Map,$@.map $^ -o $@
build/elks/%.o: src/%.c $(wildcard src/*.h) elks/Makefile
	@mkdir -p build/elks
	@$(CC) $(CFLAGS) -c $< -o $@
build/elks/screen_lines.o: src/paper_lines.c
build/elks/console.o build/elks/screen_cga.o: build/elks/%.o: elks/%.c elks/screen_cga.h $(wildcard src/*.h) elks/Makefile
	@mkdir -p build/elks
	@$(CC) $(CFLAGS) -c $< -o $@

# Stage a standalone EPT development catalogue for testing and mirror import.
.PHONY: ept
ept: build/elks/ep elks/ep.1
	@set -e; dir=build/ept/nightly; pkg=$$dir/pool/ep; \
	mkdir -p $$pkg/bin $$pkg/lib/man1; \
	install -m755 $< $$pkg/bin/ep; install -m644 elks/ep.1 $$pkg/lib/man1/ep.1; \
	rev=$$(git rev-parse --short=7 HEAD); version=0.6.4-$$rev; echo $$version >$$pkg/VERSION; \
	echo 'ep Electric Platen - Word for DOS document editor' >$$dir/desc; \
	{ echo '#ept1'; for file in /bin/ep /lib/man1/ep.1; do \
		mode=644; test "$$file" != /bin/ep || mode=755; \
		sum=$$(md5sum "$$pkg$$file" | cut -d' ' -f1); \
		echo ep $$version $$sum $$(wc -c <"$$pkg$$file") $$mode $$file; \
	done; echo '#end'; } >$$dir/index
