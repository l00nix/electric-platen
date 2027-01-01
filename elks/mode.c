#include <string.h>
#include "display.h"

/* Exact switch names leave other arguments to the calling application. */
int display_option(const char *arg)
{
    if (!strcmp(arg, "-text")) return TEXT;
    if (!strcmp(arg, "-cga")) return CGA;
    if (!strcmp(arg, "-ega")) return EGA;
    if (!strcmp(arg, "-vga")) return VGA;
    if (!strcmp(arg, "-hwvga")) return HWVGA;
    return -1;
}

/* Match ELKS paint names, but a terminal application defaults to text. */
int display_default(const char *mode)
{
    if (mode) {
        if (!strcmp(mode, "CGA")) return CGA;
        if (!strcmp(mode, "EGA")) return EGA;
        if (!strcmp(mode, "VGA")) return VGA;
        if (!strcmp(mode, "HWVGA")) return HWVGA;
    }
    return TEXT;
}
