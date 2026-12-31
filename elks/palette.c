/* Build on the host only. Let the desktop color model choose the nearest
   PC colors once, then keep just the pairs the ELKS editor displays. */
#include "color_model.h"
#include <stdio.h>

/* Write a byte in decimal. */
static void value(unsigned n) {
    if (n > 9) value(n / 10);
    putchar('0'+n%10);
}

/* Emit the labels and small PC palette for each built-in scheme. */
int main(void) {
    static const int parts[] = {COLOR_PAGE, COLOR_BOLD, COLOR_ITALIC, COLOR_UNDERLINE,
        COLOR_STRIKE, COLOR_DOUBLE_UNDERLINE, COLOR_MENU, COLOR_RIBBON, COLOR_RULER,
        COLOR_MENU_CHOSEN, COLOR_COMBINED};
    /* Use the ELKS page colors and distinguish title, guide and active item. */
    static const unsigned char original[] = {
        0x17,0x1f,0x1e,0x1b,0x1d,0x1b,0x70,0x3f,0x13,0x0f,0x1f
    };
    Palette p;
    int i;
    unsigned j;
    colors_choose(USUAL_COLORS);
    fputs("#define SCHEME_NAMES \"",stdout);
    for (i=0; i<COLOR_SCHEMES; ++i) {
        if (i) putchar('|');
        fputs(color_scheme_name(i),stdout);
    }
    puts("\"\nstatic const uint8_t __far schemes[][11] = {");
    for (i=0; i<COLOR_SCHEMES; ++i) {
        color_scheme(&p,i);
        color_apply(&p);
        putchar('{');
        for (j=0; j<sizeof parts/sizeof *parts; ++j) {
            unsigned pair = color_for(parts[j]) & 127;
            unsigned page = color_for(COLOR_PAGE) & 127;
            /* A PC can map several nearby RGB shades to one color.
               Preserve emphasis and keep active controls distinct. */
            if (j > 0 && (j < 6 || j == 10) && pair == page) pair |= 8;
            if (j == 7 && pair == (color_for(COLOR_MENU) & 127))
                pair = ((pair & 7) << 4) | (pair >> 4);
            if (j == 9 && pair == (color_for(COLOR_MENU) & 127))
                pair = ((pair & 7) << 4) | (pair >> 4);
            value(i ? pair : original[j]);
            putchar(',');
        }
        puts("},");
    }
    puts("};");
    /* One bit per ink/paper combination, using the DOS contrast rules. */
    puts("static const uint16_t __far low_contrast[] = {");
    for (i=0; i<8; ++i) {
        static const unsigned char order[] = {0,4,2,6,1,5,3,7,8,12,10,14,9,13,11,15};
        unsigned mask = 0;
        for (j=0; j<16; ++j) {
            PartColor pair = {order[j],order[i]};
            if (color_hard_to_read(pair)) mask |= 1u<<j;
        }
        value(mask);
        putchar(',');
    }
    puts("};");
    return ferror(stdout) != 0;
}
