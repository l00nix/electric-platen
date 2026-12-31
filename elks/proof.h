#ifndef EP_PROOF_H
#define EP_PROOF_H
#include "print_pages.h"
#include "sheets.h"

/* Preview and print run while the editor is idle. Repaint after either
   uses this space, including on cancellation or an output error. */
enum { COLS = 79, PREVIEW_ROWS = 23, BAND = 8, CARRIAGE = 224 };
typedef union {
    unsigned char draft[25][COLS];
    char view[PREVIEW_ROWS][COLS];
    char file[BAND][CARRIAGE+2];
    /* PDF export can borrow the first 20 rows of both screen caches.
       The progress message still paints row 20 (CGA) or 24 (text/EGA). */
    uint32_t palette[256];
    uint32_t offsets[20 * COLS / sizeof(uint32_t)];
} ConsoleCells;
extern ConsoleCells __far cells;
extern ConsoleCells __far attributes;
extern int typewriter;

const char *preview(PrintPages *pages, int graphics, char *path);
const char *plain_print(PrintPages *pages, const char *path, int device);
const char *paper(int k, int graphics, char *path, char *destination);
int layout_pictures(Sheets *book, const Sheet *page, int first, int body_top, int last_row, int origin, char *path);
int generate_list(int k);
#endif
