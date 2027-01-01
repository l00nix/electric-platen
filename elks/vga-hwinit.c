/* Open Watcom adaptation of the VGA mode sequence in ELKS
 * elkscmd/gui/vga-hwinit.c (80988d0).
 * Copyright (c) 1999, 2026 Greg Haerr <greg@censoft.com>
 * Copyright (c) 1991 David I. Bell
 *
 * The caller owns tty1. Preserve the actual text registers and font.
 * No BIOS calls, physical ROM pointers or application font buffer. */
#include "display.h"

#define SEQ  0x3c4
#define CRTC 0x3d4
#define GC   0x3ce
#define ATTR 0x3c0
#define STATUS 0x3da

static unsigned char read_port(unsigned port);
#pragma aux read_port = "in al,dx" parm [dx] value [al];
static void write_port(unsigned port, unsigned char data);
#pragma aux write_port = "out dx,al" parm [dx] [al];
static void indexed(unsigned port, unsigned char reg, unsigned char data);
#pragma aux indexed = "out dx,ax" parm [dx] [al] [ah];

struct registers {
    unsigned char misc, seq[4], crt[25], gc[9], attr[5];
};

static struct registers text_mode;
static const struct registers mode12 = {
    0xe3,
    {1, 15, 0, 6},
    {0x5f,0x4f,0x50,0x82,0x54,0x80,0x0b,0x3e,0,0x40,0,0,0,
     0,0,0x59,0xea,0x8c,0xdf,0x28,0,0xe7,4,0xe3,0xff},
    {0,0,0,0,2,0,5,15,255}, /* read plane 2 for glyphs */
    {1,0,15,0,0}
};

static unsigned char get_index(unsigned port, unsigned char reg)
{
    write_port(port, reg);
    return read_port(port+1);
}

/* Restrict direct writes to standard colour VGA 80x25, font map zero.
 * The inherited 16-colour text palette is shared by the graphics mode. */
static int save_text(void)
{
    int i;
    text_mode.misc = read_port(0x3cc);
    if (!(text_mode.misc & 1) ||
        get_index(CRTC,1) != 79 || (get_index(CRTC,9) & 31) != 15 ||
        get_index(CRTC,18) != 0x8f || (get_index(CRTC,7) & 0x42) != 2 ||
        get_index(SEQ,3) != 0 || (get_index(GC,6) & 13) != 12)
        return -1;
    /* Some adapters implement the colour port bank but lack misc
     * readback. Only reconstruct the clock for standard mode 3 timings. */
    if (text_mode.misc == 255) {
        if (get_index(CRTC,0) != 0x5f || get_index(CRTC,6) != 0xbf ||
            get_index(SEQ,2) != 3 || get_index(GC,5) != 0x10) return -1;
        text_mode.misc = (get_index(SEQ,1) & 1) ? 0x63 : 0x67;
    }
    for (i = 0; i < 4; ++i) text_mode.seq[i] = get_index(SEQ,i+1);
    for (i = 0; i < 25; ++i) text_mode.crt[i] = get_index(CRTC,i);
    for (i = 0; i < 9; ++i) text_mode.gc[i] = get_index(GC,i);
    for (i = 0; i < 5; ++i) {
        read_port(STATUS);
        write_port(ATTR,0x30+i);
        text_mode.attr[i] = read_port(ATTR+1);
    }
    read_port(STATUS);
    write_port(ATTR,0x20);
    return 0;
}

static void program(const struct registers *r)
{
    int i;
    read_port(STATUS);
    write_port(ATTR,0);
    indexed(SEQ,0,1);
    for (i = 0; i < 4; ++i) indexed(SEQ,i+1,r->seq[i]);
    write_port(0x3c2,r->misc);
    indexed(SEQ,0,3);
    indexed(CRTC,17,0);
    for (i = 0; i < 25; ++i) indexed(CRTC,i,r->crt[i]);
    for (i = 0; i < 9; ++i) indexed(GC,i,r->gc[i]);
    read_port(STATUS);
    for (i = 0; i < 5; ++i) {
        write_port(ATTR,0x10+i);
        write_port(ATTR,r->attr[i]);
    }
    write_port(ATTR,0x20);
}

/* Plane 2 still contains the text glyphs after programming the registers.
 * Park the 256 32-byte slots beyond the 38,400 visible bytes on that plane.
 * ELKS maps the same A000 selector in protected and real mode. */
static void copy_font(unsigned dest, unsigned src)
{
    volatile unsigned char __far *vram = (volatile unsigned char __far *)0xa0000000UL;
    unsigned i;
    indexed(SEQ,2,4);
    for (i = 0; i < 8192; i++) vram[dest+i] = vram[src+i];
    indexed(SEQ,2,15);
}

int vga_hwinit(void)
{
    if (save_text()) return -1;
    program(&mode12);
    copy_font(0xe000,0);
    return 0;
}

void vga_hwterm(void)
{
    copy_font(0,0xe000);
    program(&text_mode);
}
