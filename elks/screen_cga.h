#ifndef EP_SCREEN_CGA_H
#define EP_SCREEN_CGA_H

/* Three header rows and two footer rows leave 160 pixels for text. */
enum { FIRST = 3, CGA_LAST = FIRST + 16 - 1 };

/* The lower six bits combine freely on document cells. */
enum { NORMAL = 0, BRIGHT = 1, UNDER = 2, EMPHASIS = 4, SELECTED = 8,
       STRIKETHROUGH = 16, DOUBLE_LINE = 32, BAR = 64, TITLE, GUIDE, CHOSEN,
       HOT, RIBBON, BUTTON, CLOSE, TRACK, SHADOW, DIMMED, ACTIVE, EDGE, USER_RULE, SECTION_RULE, SWATCH };

const unsigned char __far *cga_shape(unsigned ch);
int pc_console(void);
unsigned __far *text_acquire(void);
void text_release(void);
int hp200lx(void);
/* Keep 25 cached rows. Center 475 scans in the VGA viewport. */
extern int planar_pitch;
#define planar_top (planar_pitch == 19 ? 2 : 0)
void paper_ink(void);
void cga_draw(int x, int y, unsigned ch, int attr);
void cga_pointer(int x, int y);
void cga_cursor(int x, int y);

#endif
