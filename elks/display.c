/* Local console ownership and mode switching for Open Watcom ELKS.
 * No display probes are made for text mode or remote terminals. */
#include <unistd.h>
#include <sys/stat.h>
#include <sys/ioctl.h>
#include <linuxmt/ntty.h>
#include "display.h"
#include "pcbios.h"

static int active, old_mode;
/* Detect the adapter before asking the BIOS to change modes. */
static unsigned ega_memory(void);
#pragma aux ega_memory = "mov ax,1200h" "mov bx,0ff10h" "int 10h" "xor bh,bh" value [bx] modify [ax cx dx];
static unsigned vga_present(void);
#pragma aux vga_present = "mov ax,1a00h" "int 10h" "xor ah,ah" value [ax] modify [bx cx dx];
/* Clear the CGA banks or the visible planar video bytes. The VGA font occupies off-screen RAM. */
static void zero_video(volatile unsigned char __far *dest, unsigned words);
#pragma aux zero_video = "xor ax,ax" "cld" "rep stosw" parm [es di] [cx] modify [ax di cx];

void display_clear(void)
{
    if (active == CGA)
        zero_video((volatile unsigned char __far *)0xb8000000UL, 8192);
    else if (active)
        zero_video((volatile unsigned char __far *)0xa0000000UL,
                   active == EGA ? 14000 : 19200);
}

/* Only switch a local colour console we can release again. */
int display_open(int mode)
{
    struct stat tty, input, out;
    unsigned info;
    if (active || (mode != CGA && mode != EGA && mode != VGA && mode != HWVGA))
        return -1;
    if (stat("/dev/tty1", &tty) || fstat(0, &input) || fstat(1, &out) ||
        !S_ISCHR(input.st_mode) || !S_ISCHR(out.st_mode) ||
        input.st_rdev != tty.st_rdev || out.st_rdev != tty.st_rdev ||
        (mode != HWVGA && protected_mode()) ||
        ioctl(0, DCGET_GRAPH, (void *)0)) return -1;
    if (mode == HWVGA) {
        if (vga_hwinit()) goto fail;
        active = mode;
        display_clear();
        return 0;
    }

    /* Real mode only. AH of function 0Fh gives columns without BDA access. */
    if (mode == EGA) {
        unsigned mem = ega_memory();
        if (!mem || mem > 3) goto fail;
    }
    if (mode == VGA && vga_present() != 0x1a) goto fail;
    info = bios(0xf00);
    old_mode = info & 127;
    if ((old_mode != 2 && old_mode != 3) || (info >> 8) != 80) goto fail;
    bios(mode);
    if ((bios(0xf00) & 127) != mode) {
        bios(old_mode);
        goto fail;
    }
    active = mode;
    return 0;
fail:
    ioctl(0, DCREL_GRAPH, (void *)0);
    return -1;
}

void display_close(void)
{
    if (!active) return;
    if (active == HWVGA) vga_hwterm();
    else bios(old_mode);
    ioctl(0, DCREL_GRAPH, (void *)0);
    active = 0;
}
