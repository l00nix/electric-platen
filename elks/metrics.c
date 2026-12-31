/* Paper always uses the PDF font description. The generated tables use
   no heap, file handles or installed font files. */
#include "printer.h"
#include "metrics.h"

int typewriter = 1;
const char *printer_file(void) { return typewriter ? "" : "pdf.epf"; }
int printer_breaks_active(void) { return !typewriter; }
int printer_font_shape(int n) { return n < 8 ? SHAPE_MONO : n < 16 ? SHAPE_SANS : SHAPE_SERIF; }
int printer_fixed_width(int n, int size) { return n < 8 ? 6*size : 0; }

/* Look up the width in thousandths of an em and return rounded twips. */
int printer_letter_width(int n, int bold, int italic, int size, uint32_t letter) {
    unsigned face, index;
    int width;
    if (n < 8) return 6*size;
    face = faces[(n < 16 ? 0 : 4) + !!bold + 2*!!italic];
    if (letter >= 32 && letter < 256) index = (unsigned)letter - 32;
    else {
        index = 224;
        while (index < WIDTH_COUNT && extra_letters[index-224] != letter) ++index;
        if (index == WIDTH_COUNT) index = '0'-32;
    }
    width = (int)(((long)sizes[widths[face*WIDTH_COUNT + index]] * size + 50) / 100);
    return width ? width : 1;
}

/* Cache one alphabet for the fast ASCII line breaker. */
const uint16_t *printer_ready_widths(int n, int size, int bold, int italic, int capitals, int small) {
    static uint16_t ready[95];
    static int last = -1, previous_size, previous_flags;
    int flags = !!bold + 2*!!italic + 4*!!capitals + 8*!!small;
    unsigned c;
    if (n == last && previous_size == size && previous_flags == flags) return ready;
    for (c = 32; c < 127; ++c) {
        int upper = (capitals || small) && c >= 'a' && c <= 'z';
        int pts = upper && small ? size*4/5 : size;
        ready[c-32] = printer_letter_width(n,bold,italic,pts ? pts : 1,upper ? c-32 : c);
    }
    last = n;
    previous_size = size;
    previous_flags = flags;
    return ready;
}
