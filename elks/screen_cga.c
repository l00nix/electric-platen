/* 640x200 CGA and 640x350 planar EGA for the local ELKS console. */
#include "screen_cga.h"
#include <sys/ioctl.h>
#include <linuxmt/ntty.h>
#include <sys/stat.h>
#include <unistd.h>

typedef volatile unsigned char __far *Video;
static unsigned previous_mode;

/* Preserve the C environment across a video BIOS call. */
static unsigned video(unsigned ax);
#pragma aux video = "push bp" "push ds" "push es" "int 10h" "pop es" "pop ds" "pop bp" "and ax,7fh" \
    parm [ax] value [ax] modify [bx cx dx si di];

/* Restore the BIOS text mode before handing display memory back to ELKS. */
void cga_close(void) {
    video(previous_mode);
    ioctl(0, DCREL_GRAPH, (void *)0);
}

/* ELKS console minors start at tty1. Pseudo-terminals start at 8 and
   serial ports at 64. Return the console number, or zero for remote I/O. */
int pc_console(void) {
    struct stat console, in, out;
    if (stat("/dev/tty1", &console) || fstat(0, &in) || fstat(1, &out) ||
        in.st_rdev != out.st_rdev || (unsigned)(in.st_rdev-console.st_rdev) >= 8) return 0;
    return 1 + in.st_rdev-console.st_rdev;
}

/* A virtual console may be buffered in RAM. Verify a change at the
   top left before using page zero, and lock out switches as we paint. */
unsigned __far *text_acquire(void) {
    const Video page = (Video)0xb8000000UL;
    unsigned mode = video(0x0f00);
    char probe[] = "\033[0m\033[H ";
    if ((mode != 2 && mode != 3) || *(unsigned __far *)0x0040004aUL != 80) return 0;
    if (*page == ' ') probe[7] = 'F';
    if (write(1,probe,8) != 8 || ioctl(0,DCGET_GRAPH,(void *)0)) return 0;
    if (*page == probe[7]) return (unsigned __far *)page;
    text_release();
    return 0;
}

/* Hand cursor positioning and later changes back to the console. */
void text_release(void) {
    ioctl(0,DCREL_GRAPH,(void *)0);
}

/* Match the HP 200LX BIOS model reply as ELXcap does. Read the ROM
   without executing firmware or changing any video registers. */
int hp200lx(void) {
    const unsigned char __far *rom = (const unsigned char __far *)0xf0000000UL;
    static const unsigned char reply[] = {0xbb,0x50,0x48,0xb9,2,1,0xba};
    unsigned i, j;
    for (i=0; i<13; ++i)
        if (rom[0xff36+i] != "ROM BIOS Ver "[i]) return 0;
    for (i=0xd000; i<=0xe000-10; ++i) {
        if (rom[i] != reply[0]) continue;
        for (j=1; j<sizeof reply && rom[i+j]==reply[j]; ++j) {}
        if (j==sizeof reply && rom[i+8]==2 && rom[i+9]==0xcf) return 1;
    }
    return 0;
}

int ega;
static int planes = -1;

/* On a CGA BIOS the EGA information call leaves BL unchanged. */
static unsigned memory_code(void);
#pragma aux memory_code = "mov ax,1200h" "mov bx,0ff10h" "int 10h" "xor bh,bh" \
    value [bx] modify [ax cx dx];

/* Write a graphics controller index and its data in one bus operation. */
static void controller(unsigned reg);
#pragma aux controller = "mov dx,3ceh" "out dx,ax" parm [ax] modify [dx];

/* Restore ordinary monochrome writes for paper and cursor operations. */
void paper_ink(void) {
    if (ega && planes != -1) {
        controller(1);
        planes = -1;
    }
}

/* Never change the local screen for a serial or remote terminal. */
int cga_open(void) {
    if (pc_console() != 1 || (ega && memory_code() > 3) || ioctl(0, DCGET_GRAPH, (void *)0) != 0) return 0;
    previous_mode = video(0x0f00);
    if (previous_mode != 2 && previous_mode != 3) {
        ioctl(0, DCREL_GRAPH, (void *)0);
        return 0;
    }
    video(ega ? 0x10 : 6);
    if (video(0x0f00) == (ega ? 0x10 : 6)) return 1;
    cga_close();
    return 0;
}

/* Original five-dot ASCII forms, one number per scanline. */
static const unsigned char __far cga_font[95][7] = {
    { 0, 0, 0, 0, 0, 0, 0}, /* space */
    { 4, 4, 4, 4, 4, 0, 4}, /* ! */
    {10,10,10, 0, 0, 0, 0}, /* " */
    {10,10,31,10,31,10,10}, /* # */
    { 4,15,20,14, 5,30, 4}, /* $ */
    {24,25, 2, 4, 8,19, 3}, /* % */
    {12,18,20, 8,21,18,13}, /* & */
    { 4, 4, 8, 0, 0, 0, 0}, /* ' */
    { 2, 4, 8, 8, 8, 4, 2}, /* ( */
    { 8, 4, 2, 2, 2, 4, 8}, /* ) */
    { 0, 4,21,14,21, 4, 0}, /* * */
    { 0, 4, 4,31, 4, 4, 0}, /* + */
    { 0, 0, 0, 0, 0, 4, 8}, /* , */
    { 0, 0, 0,31, 0, 0, 0}, /* - */
    { 0, 0, 0, 0, 0, 0, 4}, /* . */
    { 0, 1, 2, 4, 8,16, 0}, /* / */
    {14,17,19,21,25,17,14}, /* 0 */
    { 4,12, 4, 4, 4, 4,14},
    {14,17, 1, 2, 4, 8,31},
    {30, 1, 1,14, 1, 1,30},
    { 2, 6,10,18,31, 2, 2},
    {31,16,16,30, 1, 1,30},
    { 6, 8,16,30,17,17,14},
    {31, 1, 2, 4, 8, 8, 8},
    {14,17,17,14,17,17,14},
    {14,17,17,15, 1, 2,12}, /* 9 */
    { 0, 0, 4, 0, 0, 4, 0}, /* : */
    { 0, 0, 4, 0, 0, 4, 8}, /* semicolon */
    { 0, 2, 4, 8, 4, 2, 0},
    { 0, 0,31, 0,31, 0, 0},
    { 0, 8, 4, 2, 4, 8, 0},
    {14,17, 1, 2, 4, 0, 4},
    {14,17,23,21,23,16,14}, /* @ */
    {14,17,17,31,17,17,17}, /* A */
    {30,17,17,30,17,17,30},
    {14,17,16,16,16,17,14},
    {30,17,17,17,17,17,30},
    {31,16,16,30,16,16,31},
    {31,16,16,30,16,16,16},
    {14,17,16,23,17,17,15},
    {17,17,17,31,17,17,17},
    {14, 4, 4, 4, 4, 4,14},
    { 7, 2, 2, 2, 2,18,12},
    {17,18,20,24,20,18,17},
    {16,16,16,16,16,16,31},
    {17,27,21,21,17,17,17},
    {17,25,25,21,19,19,17},
    {14,17,17,17,17,17,14},
    {30,17,17,30,16,16,16},
    {14,17,17,17,21,18,13},
    {30,17,17,30,20,18,17},
    {15,16,16,14, 1, 1,30},
    {31, 4, 4, 4, 4, 4, 4},
    {17,17,17,17,17,17,14},
    {17,17,17,17,17,10, 4},
    {17,17,17,21,21,21,10},
    {17,17,10, 4,10,17,17},
    {17,17,10, 4, 4, 4, 4},
    {31, 1, 2, 4, 8,16,31}, /* Z */
    {14, 8, 8, 8, 8, 8,14},
    { 0,16, 8, 4, 2, 1, 0},
    {14, 2, 2, 2, 2, 2,14},
    { 4,10,17, 0, 0, 0, 0},
    { 0, 0, 0, 0, 0, 0,31},
    { 8, 4, 0, 0, 0, 0, 0},
    { 0, 0,14, 1,15,17,15}, /* a */
    {16,16,30,17,17,17,30},
    { 0, 0,15,16,16,16,15},
    { 1, 1,15,17,17,17,15},
    { 0, 0,14,17,31,16,14},
    { 6, 8, 8,30, 8, 8, 8},
    { 0,15,17,17,15, 1,14},
    {16,16,30,17,17,17,17},
    { 4, 0,12, 4, 4, 4,14},
    { 2, 0, 6, 2, 2,18,12},
    {16,16,18,20,24,20,18},
    {12, 4, 4, 4, 4, 4,14},
    { 0, 0,26,21,21,21,21},
    { 0, 0,30,17,17,17,17},
    { 0, 0,14,17,17,17,14},
    { 0,30,17,17,30,16,16},
    { 0,15,17,17,15, 1, 1},
    { 0, 0,22,25,16,16,16},
    { 0, 0,15,16,14, 1,30},
    { 8, 8,30, 8, 8, 8, 6},
    { 0, 0,17,17,17,19,13},
    { 0, 0,17,17,17,10, 4},
    { 0, 0,17,17,21,21,10},
    { 0, 0,17,10, 4,10,17},
    { 0,17,17,17,15, 1,14},
    { 0, 0,31, 2, 4, 8,31}, /* z */
    { 2, 4, 4, 8, 4, 4, 2},
    { 4, 4, 4, 4, 4, 4, 4},
    { 8, 4, 4, 2, 4, 4, 8},
    { 0, 0, 9,22, 0, 0, 0}
};

/* Original Latin-1 forms on the same five by seven grid as ASCII.
   The editor and the enlarged page preview use the same outlines. */
static const unsigned char __far latin[96][7] = {
    { 0, 0, 0, 0, 0, 0, 0}, /* U+00A0 */
    { 4, 0, 4, 4, 4, 4, 4},
    { 4,14,21,20,21,14, 4},
    { 6, 9, 8,30, 8, 8,31},
    { 0,17,14,10,14,17, 0},
    {17,10, 4,14, 4,14, 4},
    { 4, 4, 4, 0, 4, 4, 4},
    { 7, 8,14,17,14, 2,28},
    {10, 0, 0, 0, 0, 0, 0}, /* U+00A8 */
    {14,17,21,25,21,17,14},
    {14, 2,14,14, 0,14, 0},
    { 0, 5,10,20,10, 5, 0},
    { 0, 0, 0,31, 1, 1, 0},
    { 0, 0, 0,14, 0, 0, 0},
    {14,17,29,25,21,17,14},
    {31, 0, 0, 0, 0, 0, 0},
    { 4,10, 4, 0, 0, 0, 0}, /* U+00B0 */
    { 0, 4,14, 4, 0,14, 0},
    {12, 2, 4, 8,14, 0, 0},
    {12, 2, 4, 2,12, 0, 0},
    { 2, 4, 0, 0, 0, 0, 0},
    { 0, 0,17,17,17,30,16},
    {15,29,29,13, 5, 5, 5},
    { 0, 0, 0, 4, 0, 0, 0},
    { 0, 0, 0, 0, 0, 2, 4}, /* U+00B8 */
    { 4,12, 4, 4,14, 0, 0},
    { 4,10,10, 4, 0,14, 0},
    { 0,20,10, 5,10,20, 0},
    {17,18,20,10,22,15, 2},
    {17,18,20,10,21, 2, 7},
    {25,10,20,26, 6,15, 2},
    { 4, 0, 4, 8,16,17,14},
    { 8, 4,14,17,31,17,17}, /* U+00C0 */
    { 2, 4,14,17,31,17,17},
    { 4,10,14,17,31,17,17},
    { 9,22,14,17,31,17,17},
    {10, 0,14,17,31,17,17},
    { 4,10, 4,10,17,31,17},
    {15,20,20,23,28,20,23},
    {14,17,16,16,17,14, 4},
    { 8, 4,31,16,30,16,31}, /* U+00C8 */
    { 2, 4,31,16,30,16,31},
    { 4,10,31,16,30,16,31},
    {10, 0,31,16,30,16,31},
    { 8, 4,14, 4, 4, 4,14},
    { 2, 4,14, 4, 4, 4,14},
    { 4,10,14, 4, 4, 4,14},
    {10, 0,14, 4, 4, 4,14},
    {30, 9, 9,29, 9, 9,30}, /* U+00D0 */
    { 9,22,17,25,21,19,17},
    { 8, 4,14,17,17,17,14},
    { 2, 4,14,17,17,17,14},
    { 4,10,14,17,17,17,14},
    { 9,22,14,17,17,17,14},
    {10, 0,14,17,17,17,14},
    { 0,17,10, 4,10,17, 0},
    {15,17,19,21,25,17,30}, /* U+00D8 */
    { 8, 4,17,17,17,17,14},
    { 2, 4,17,17,17,17,14},
    { 4,10,17,17,17,17,14},
    {10, 0,17,17,17,17,14},
    { 2, 4,17,10, 4, 4, 4},
    {16,30,17,17,30,16,16},
    {12,18,18,28,18,17,22},
    { 8, 4,14, 1,15,17,15}, /* U+00E0 */
    { 2, 4,14, 1,15,17,15},
    { 4,10,14, 1,15,17,15},
    { 9,22,14, 1,15,17,15},
    {10, 0,14, 1,15,17,15},
    { 4,10, 4,15,17,17,15},
    { 0, 0,26, 5,15,20,15},
    { 0, 0,14,16,16,14, 4},
    { 8, 4,14,17,31,16,14}, /* U+00E8 */
    { 2, 4,14,17,31,16,14},
    { 4,10,14,17,31,16,14},
    {10, 0,14,17,31,16,14},
    { 8, 4,12, 4, 4, 4,14},
    { 2, 4,12, 4, 4, 4,14},
    { 4,10,12, 4, 4, 4,14},
    {10, 0,12, 4, 4, 4,14},
    {10, 4,10, 1,15,17,14}, /* U+00F0 */
    { 9,22, 0,22,25,17,17},
    { 8, 4,14,17,17,17,14},
    { 2, 4,14,17,17,17,14},
    { 4,10,14,17,17,17,14},
    { 9,22,14,17,17,17,14},
    {10, 0,14,17,17,17,14},
    { 0, 4, 0,31, 0, 4, 0},
    { 0, 0,15,19,21,25,30}, /* U+00F8 */
    { 8, 4,17,17,17,19,13},
    { 2, 4,17,17,17,19,13},
    { 4,10,17,17,17,19,13},
    {10, 0,17,17,17,19,13},
    { 2, 4,17,17,15, 1,14},
    {16,16,30,17,30,16,16},
    {10, 0,17,17,15, 1,14},
};

/* The remaining PC symbols, including box corners. Keep only one
   outline per character shared by pages 437 and 850. */
static const struct { unsigned code; unsigned char bits[7]; } __far symbols[] = {
    {0x0131,{ 0, 0,12, 4, 4, 4,14}},
    {0x0192,{ 3, 4, 4,14, 4, 4,24}},
    {0x0393,{31,17,16,16,16,16,16}},
    {0x0398,{14,17,17,31,17,17,14}},
    {0x03a3,{31,16, 8, 4, 8,16,31}},
    {0x03a6,{ 4,14,21,21,21,14, 4}},
    {0x03a9,{14,17,17,17,10,10,27}},
    {0x03b1,{ 0, 0,13,18,18,18,13}},
    {0x03b4,{12,18, 8,14,17,17,14}},
    {0x03b5,{ 0, 0,15,16,12,16,15}},
    {0x03c0,{ 0, 0,31,10,10,10, 9}},
    {0x03c3,{ 0, 0,15,18,18,18,12}},
    {0x03c4,{ 0, 0,31, 4, 4, 4, 3}},
    {0x03c6,{ 0, 4,14,21,21,14, 4}},
    {0x2017,{ 0, 0, 0, 0,31, 0,31}},
    {0x207f,{ 0,12,10,10, 0, 0, 0}},
    {0x20a7,{24,20,24,23,18,19, 0}},
    {0x2219,{ 0, 0, 0, 4, 0, 0, 0}},
    {0x221a,{ 1, 1, 2, 2,20,12, 4}},
    {0x221e,{ 0, 0,10,21,21,10, 0}},
    {0x2229,{ 0, 0,14,17,17,17,17}},
    {0x2248,{ 0, 0, 9,22, 9,22, 0}},
    {0x2261,{ 0,31, 0,31, 0,31, 0}},
    {0x2264,{ 2, 4, 8, 4, 2, 0,14}},
    {0x2265,{ 8, 4, 2, 4, 8, 0,14}},
    {0x2310,{ 0, 0, 0,31,16,16, 0}},
    {0x2320,{ 3, 4, 4, 4, 4, 4, 4}},
    {0x2321,{ 4, 4, 4, 4, 4, 4,24}},
    {0x2500,{ 0, 0, 0,31, 0, 0, 0}},
    {0x2502,{ 4, 4, 4, 4, 4, 4, 4}},
    {0x250c,{ 0, 0, 0, 7, 4, 4, 4}},
    {0x2510,{ 0, 0, 0,28, 4, 4, 4}},
    {0x2514,{ 4, 4, 4, 7, 0, 0, 0}},
    {0x2518,{ 4, 4, 4,28, 0, 0, 0}},
    {0x251c,{ 4, 4, 4, 7, 4, 4, 4}},
    {0x2524,{ 4, 4, 4,28, 4, 4, 4}},
    {0x252c,{ 0, 0, 0,31, 4, 4, 4}},
    {0x2534,{ 4, 4, 4,31, 0, 0, 0}},
    {0x253c,{ 4, 4, 4,31, 4, 4, 4}},
    {0x2550,{ 0, 0,31, 0,31, 0, 0}},
    {0x2551,{10,10,10,10,10,10,10}},
    {0x2552,{ 0, 0, 7, 4, 7, 4, 4}},
    {0x2553,{ 0, 0, 0,15,10,10,10}},
    {0x2554,{ 0, 0, 7,10,15,10,10}},
    {0x2555,{ 0, 0,28, 4,28, 4, 4}},
    {0x2556,{ 0, 0, 0,30,10,10,10}},
    {0x2557,{ 0, 0,28,10,30,10,10}},
    {0x2558,{ 4, 4, 7, 4, 7, 0, 0}},
    {0x2559,{10,10,10,15, 0, 0, 0}},
    {0x255a,{10,10,15,10, 7, 0, 0}},
    {0x255b,{ 4, 4,28, 4,28, 0, 0}},
    {0x255c,{10,10,10,30, 0, 0, 0}},
    {0x255d,{10,10,30,10,28, 0, 0}},
    {0x255e,{ 4, 4, 7, 4, 7, 4, 4}},
    {0x255f,{10,10,10,15,10,10,10}},
    {0x2560,{10,10,15,10,15,10,10}},
    {0x2561,{ 4, 4,28, 4,28, 4, 4}},
    {0x2562,{10,10,10,30,10,10,10}},
    {0x2563,{10,10,30,10,30,10,10}},
    {0x2564,{ 0, 0,31, 4,31, 4, 4}},
    {0x2565,{ 0, 0, 0,31,10,10,10}},
    {0x2566,{ 0, 0,31,10,31,10,10}},
    {0x2567,{ 4, 4,31, 4,31, 0, 0}},
    {0x2568,{10,10,10,31, 0, 0, 0}},
    {0x2569,{10,10,31,10,31, 0, 0}},
    {0x256a,{ 4, 4,31, 4,31, 4, 4}},
    {0x256b,{10,10,10,31,10,10,10}},
    {0x256c,{10,10,31,10,31,10,10}},
    {0x2580,{31,31,31,31, 0, 0, 0}},
    {0x2584,{ 0, 0, 0,31,31,31,31}},
    {0x2588,{31,31,31,31,31,31,31}},
    {0x258c,{28,28,28,28,28,28,28}},
    {0x2590,{ 7, 7, 7, 7, 7, 7, 7}},
    {0x2591,{17, 0, 4, 0,17, 0, 4}},
    {0x2592,{21,10,21,10,21,10,21}},
    {0x2593,{27,31,14,31,27,31,14}},
    {0x25a0,{ 0,31,31,31,31,31, 0}},
};

/* The preview already has Unicode. Draft converts the DOC byte first. */
const unsigned char __far *cga_shape(unsigned ch) {
    if (ch >= 32 && ch <= 126) return cga_font[ch-32];
    if (ch >= 160 && ch <= 255) return latin[ch-160];
    {
        int lo = 0, hi = sizeof symbols / sizeof *symbols;
        while (lo < hi) {
            int mid = (lo+hi)/2;
            if (symbols[mid].code == ch) return symbols[mid].bits;
            if (symbols[mid].code > ch) hi = mid;
            else lo = mid+1;
        }
    }
    return cga_font['?'-32];
}

/* CGA alternates even and odd scanlines between two 8 KiB banks. */
static Video cell(int x, int y) {
    int extra = y < FIRST ? 0 : y <= CGA_LAST ? y-FIRST : CGA_LAST-FIRST+1;
    if (ega) return (Video)0xa0000000UL + y*1120 + x;
    return (Video)0xb8000000UL + 320*y + 80*extra + x;
}

/* Use set/reset for planes common to both colors. The remaining planes
   get the shape or its inverse. Each pair has one color a subset of the
   other, so EGA needs just one write per scanline. */
static unsigned ega_ink(int attr) {
    static const unsigned char pairs[] = {0x70,0x3f,0x1b,0x0f,0x74,0x1f,0x70,0x4f,0x70,0x00,0x78,0x3f,0x71};
    int pair = attr >= BAR ? pairs[attr-BAR] : (attr & SELECTED) ? 0x70 :
               (attr & BRIGHT) ? 0x1f : 0x17;
    int bg = pair >> 4, fg = pair & 15;
    if (planes != pair) {
        controller((bg & fg) << 8);
        controller(((15 ^ bg ^ fg) << 8) | 1);
        planes = pair;
    }
    return fg < bg ? 255 : 0;
}

/* Share the glyph and decoration work. CGA uses alternate banks. EGA
   repeats the stems to fill 14 scans and reserves two for underlines. */
void cga_draw(int x, int y, unsigned ch, int attr) {
    static const unsigned char __far arrows[][7] = {
        {0,0,31,14,4,0,0}, {4,14,21,4,4,4,4}, {4,4,4,4,21,14,4}
    };
    const unsigned char __far *glyph;
    int ui = attr;
    Video dest = cell(x,y);
    unsigned mask = 0;
    int i;
    if (ega) mask = ega_ink(attr);
    if (attr >= BAR) {
        if (!ega && (attr == BAR || attr == TRACK || attr == BUTTON || attr == DIMMED || attr == EDGE || attr == HOT || attr == CLOSE)) mask = 255;
        attr = (attr == CHOSEN || attr == HOT || attr == CLOSE) ? BRIGHT : NORMAL;
    } else if (attr & SELECTED) mask = 255;
    /* Most cells in a repaint are spaces. Skip font and style work on
       the PPC512 and advance down both banks at once. */
    if (!ega && ch == ' ' && !(attr & (UNDER|DOUBLE_LINE|STRIKETHROUGH))) {
        for (i = y >= FIRST && y <= CGA_LAST ? 5 : 4; i; --i) {
            *dest = mask;
            dest[8192] = mask;
            dest += 80;
        }
        return;
    }
    if (ui == BUTTON && ch == 'v' && (x == 21 || x == 41 || x == 71)) glyph = arrows[0];
    else if (ui == TITLE && x == 78 && (ch == '^' || ch == 'v')) glyph = arrows[ch == '^' ? 1 : 2];
    else glyph = cga_shape(ch);
    /* Plain CGA text needs no decoration or per-scanline bank tests. */
    if (!ega && !attr && !mask) {
        /* Even scans start at zero, odd scans at 8192. */
        dest[0] = glyph[0] << 2;
        dest[8192] = glyph[1] << 2;
        dest[80] = glyph[2] << 2;
        dest[8272] = glyph[3] << 2;
        dest[160] = glyph[4] << 2;
        dest[8352] = glyph[5] << 2;
        dest[240] = glyph[6] << 2;
        dest[8432] = 0;
        if (y >= FIRST && y <= CGA_LAST) dest[320] = dest[8512] = 0;
        return;
    }
    if (ega) { *dest = mask; dest += 80; }
    for (i = 0; i < 7; ++i) {
        unsigned bits = glyph[i] << 2;
        if (attr & EMPHASIS) {
            if (i < 3) bits >>= 1;
            else if (i >= 5) bits <<= 1;
        }
        /* Give the 14-scan EGA capitals and ordinary letters a wider
           middle. Leave room on both sides for a sloping stroke. */
        if (ega && !(attr & EMPHASIS)) bits = ((bits & 0x70) << 1) | (bits & 0x1c);
        if (attr & BRIGHT) bits |= bits >> 1;
        if (i == 3 && (attr & STRIKETHROUGH)) bits = 255;
        *dest = bits ^ mask;
        if (ega) {
            dest += 80;
            if (i > 0 && i < 6 && i != 3) {
                *dest = bits ^ mask;
                dest += 80;
            }
        } else dest += (i & 1) ? 80-8192 : 8192;
    }
    if (ega) {
        if (attr & DOUBLE_LINE) dest[-80] = 255 ^ mask;
        *dest = mask;
        dest[80] = (attr & (UNDER|DOUBLE_LINE) ? 255 : 0) ^ mask;
    } else {
        *dest = (attr & DOUBLE_LINE ? 255 : 0) ^ mask;
        if (y >= FIRST && y <= CGA_LAST) {
            dest += 80-8192;
            *dest = (attr & UNDER ? 255 : 0) ^ mask;
            dest[8192] = (attr & DOUBLE_LINE ? 255 : 0) ^ mask;
        }
    }
}

/* Watcom can elide a discarded far read even through a volatile pointer.
   The read MUST load the four latches before the hardware XOR write. */
static void xor_planes(Video dest, unsigned char bits);
#pragma aux xor_planes = "mov ah,es:[bx]" "mov es:[bx],al" parm [es bx] [al] modify [ah];

/* Hardware XOR restores every plane, even across a colored button. */
static void toggle(int x, int y, const unsigned char *shape) {
    Video dest = cell(x,y);
    int i;
    if (ega) {
        paper_ink();
        controller(0x1803);
    }
    for (i=0; i<(ega && !shape ? 12 : 8); ++i) {
        unsigned char bits = shape ? shape[i] : 128;
        if (ega) {
            xor_planes(dest,bits);
            dest += 80;
        } else {
            *dest ^= bits;
            dest += (i & 1) ? 80-8192 : 8192;
        }
    }
    if (ega) controller(3);
}

/* Show or erase the insertion bar. */
void cga_cursor(int x, int y) { toggle(x,y,0); }

/* Show or erase the pointer without saving a rectangle. */
void cga_pointer(int x, int y) {
    static const unsigned char arrow[8] = {128,192,224,240,248,224,176,24};
    toggle(x,y,arrow);
}
