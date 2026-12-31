#ifndef EP_SCREEN_CGA_H
#define EP_SCREEN_CGA_H

/* Three header rows and two footer rows leave 160 pixels for text. */
enum { FIRST = 3, CGA_LAST = FIRST + 16 - 1 };

/* The lower four bits combine freely on document cells. */
enum { NORMAL = 0, BRIGHT = 1, UNDER = 2, EMPHASIS = 4, SELECTED = 8,
       BAR = 16, TITLE, GUIDE, CHOSEN };

int cga_open(void);
void cga_close(void);
void cga_draw(int x, int y, unsigned char ch, int attr);
void cga_cursor(int x, int y);

#endif
