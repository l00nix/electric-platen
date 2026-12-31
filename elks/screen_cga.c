/* Monochrome 640x200 CGA for the local ELKS console. */
#include "screen_cga.h"
#include <sys/ioctl.h>
#include <linuxmt/ntty.h>
#include <sys/stat.h>

typedef volatile unsigned char __far *Video;
static unsigned previous_mode;

/* Preserve the C environment across a video BIOS call. */
static unsigned video(unsigned ax) {
    __asm__ volatile (
        "push %%ds\n\tpush %%es\n\tpush %%bp\n\tpush %%si\n\tpush %%di\n\t"
        "int $0x10\n\t"
        "pop %%di\n\tpop %%si\n\tpop %%bp\n\tpop %%es\n\tpop %%ds"
        : "+a"(ax) : : "bx", "cx", "dx", "cc", "memory");
    return ax & 0x7f;
}

/* Restore the BIOS text mode before handing display memory back to ELKS. */
void cga_close(void) {
    video(previous_mode);
    ioctl(0, DCREL_GRAPH, (void *)0);
}

/* Never change the local screen for a serial or remote terminal. */
int cga_open(void) {
    struct stat console, in, out;
    if (stat("/dev/tty1", &console) || fstat(0, &in) || fstat(1, &out) ||
        in.st_rdev != console.st_rdev || out.st_rdev != console.st_rdev ||
        ioctl(0, DCGET_GRAPH, (void *)0) != 0) return 0;
    previous_mode = video(0x0f00);
    if (previous_mode != 2 && previous_mode != 3) {
        ioctl(0, DCREL_GRAPH, (void *)0);
        return 0;
    }
    video(6);
    if (video(0x0f00) == 6) return 1;
    cga_close();
    return 0;
}

/* Original five-dot ASCII forms, one number per scanline. */
static const unsigned char font[95][7] = {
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

/* CGA alternates even and odd scanlines between two 8 KiB banks. */
static Video cell(int x, int y) {
    int extra = y < FIRST ? 0 : y <= CGA_LAST ? y-FIRST : CGA_LAST-FIRST+1;
    return (Video)0xb8000000UL + 320*y + 80*extra + x;
}

/* Each cell takes one byte per scanline. The body has a dedicated
 * underline with one blank scanline on either side. */
void cga_draw(int x, int y, unsigned char ch, int attr) {
    const unsigned char *glyph = font[(ch >= 32 && ch <= 126 ? ch : '?')-32];
    Video dest = cell(x,y);
    unsigned char mask;
    int i;
    if (attr >= BAR) attr = attr == BAR ? SELECTED : attr == CHOSEN ? BRIGHT : NORMAL;
    mask = (attr & SELECTED) ? 255 : 0;
    for (i = 0; i < 7; ++i) {
        unsigned bits = glyph[i] << 2;
        if (attr & EMPHASIS) {
            if (i < 3) bits >>= 1;
            else if (i >= 5) bits <<= 1;
        }
        if (attr & BRIGHT) bits |= bits >> 1;
        *dest = bits ^ mask;
        dest += (i & 1) ? 80-8192 : 8192;
    }
    *dest = mask;
    if (y >= FIRST && y <= CGA_LAST) {
        dest += 80-8192;
        *dest = (attr & UNDER ? 255 : 0) ^ mask;
        dest[8192] = mask;
    }
}

/* A reversible insertion bar also works over selected or underlined text. */
void cga_cursor(int x, int y) {
    Video dest = cell(x,y);
    int i;
    for (i = 0; i < 4; ++i) {
        *dest ^= 0x80;
        dest[8192] ^= 0x80;
        dest += 80;
    }
}
