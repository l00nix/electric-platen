/* Electric Platen for an 80 by 25 ELKS console. One document per process.
 * Positions are original document byte offsets, including both bytes of CR LF. */
#include "screen_cga.h"
#include "display.h"
#include "commands.h"
#include "store.h"
#include "insert.h"
#include "word_file.h"
#include "text_file.h"
#include "properties.h"
#include "styles.h"
#include "style_sheet.h"
#include "view_settings.h"
#include "paper_lines.h"
#include "codepage.h"
#include "utf8.h"
#include <errno.h>
#include <stdlib.h>
#include <signal.h>
#include <string.h>
#include <termios.h>
#include <unistd.h>
#include "proof.h"
#include "pages.h"
#include "paths.h"
#include <sys/stat.h>
#include <sys/time.h>

enum { WIDTH = 79, ROWS = 25, BODY = 77 };
static int last_row = 22, body_top = FIRST, hint_row, thumb, thumb_end, wide;
static int graphics, overtype;
static unsigned __far *direct;
int interactive, local_pc;
Editor ed;
#define doc (ed.document)
ViewSettings view_settings;
LineBreaker layout;
static TextLine current;
static uint32_t previous[ROWS];
static int previous_part[ROWS], draft_width, skip_rows;
static Sheets *pages;
static Pages draft;
static PagePoint here, points[32];
static const Sheet *page;
static const SheetPiece *caret;
static int paged, shift, first_row, inset;
uint32_t pos, top, mark = NONE;
static int cy, cx, pan, goal = -1;
static char path[PATH_CAP];
const char *message;
static struct termios saved;

static char output[256];
static unsigned used;
static int invalidate = 1;
#define screen cells.draft
#define colors attributes.draft
static unsigned char row[WIDTH], ink[WIDTH];
/* Flush complete runs instead of issuing a system call for each character. */
static void flush(void) {
    unsigned i = 0;
    while (i < used) {
        int n = write(1, output+i, used-i);
        if (n <= 0) { stopped = 1; break; }
        i += n;
    }
    used = 0;
}

/* Append one terminal byte. */
static void emit(char c) {
    if (used == sizeof output) flush();
    output[used++] = c;
}

/* Convert a non-ASCII document byte to the PC display character. */
static int pc_byte(unsigned char byte) {
    int pc;
    uint32_t ch;
    if (doc.code_page == 437) return byte == 255 ? ' ' : byte;
    ch = letter_from_byte(byte,doc.code_page);
    pc = byte_from_letter(ch,437);
    return pc < 0 || pc == 255 ? (ch == 160 ? ' ' : '?') : pc;
}

/* Cached cells hold one byte in the document's code page. */
static void emit_cell(unsigned char byte) {
    if (byte < 128) emit(byte);
    else if (local_pc) emit(pc_byte(byte));
    else {
        char utf[4];
        int i, n = put_letter(utf,letter_from_byte(byte,doc.code_page));
        for (i=0; i<n; ++i) emit(utf[i]);
    }
}

/* Queue a string. */
static void send_text(const char *s) { while (*s) emit(*s++); }

/* The ELKS text console has only colors. Serial and network terminals
   can combine bold, italic, underline and strikeout in the same cell. */
static void pen(int color) {
    static const char ansi[] = "04261537";
    int pair = scheme_ink(!local_pc && color < BAR && color != SELECTED ? NORMAL : color);
    send_text("\033[0;3");
    emit(ansi[pair & 7]);
    send_text(";4");
    emit(ansi[pair >> 4]);
    if (local_pc || color >= BAR) color = NORMAL;
    if ((pair & 8) || (color & BRIGHT)) send_text(";1");
    if (color & EMPHASIS) send_text(";3");
    if (color & (UNDER|DOUBLE_LINE)) send_text(";4");
    if (color & STRIKETHROUGH) send_text(";9");
    emit('m');
}

/* Decimal output for 1-based console coordinates. */
static void number(int n) {
    if (n >= 10) emit('0'+n/10);
    emit('0'+n%10);
}

/* Move from zero-based coordinates. */
static void at(int y, int x) {
    send_text("\033["); number(y+1); emit(';'); number(x+1); emit('H');
}

/* Prepare one line. Leave the last screen column untouched to avoid auto-wrap. */
static void blank(int color) {
    memset(row, ' ', WIDTH);
    memset(ink, color, WIDTH);
}

/* Labels, including user-supplied names, must not contain control sequences. */
static void label(int x, const char *s, int color) {
    while (*s && x < WIDTH) {
        row[x] = *s >= 32 && *s < 127 ? *s : '?';
        ink[x++] = color;
        ++s;
    }
}

/* Restore the cached row before repainting a partial line. */
static void saved_row(int y) {
    int x;
    memcpy(row,screen[y],WIDTH);
    for (x=0; x<WIDTH; ++x) ink[x] = colors[y][x];
}

/* On real CGA, the important case is one new letter on one line. */
static void paint(int y) {
    int x = 0, end = WIDTH, last = -1;
    if (view_settings.vertical_scroll && y >= body_top && y <= last_row) {
        row[WIDTH-1] = y == body_top ? '^' : y == last_row ? 'v' : ' ';
        ink[WIDTH-1] = y == body_top || y == last_row || (y >= thumb && y < thumb_end) ? TITLE : TRACK;
    }
    while (x < end && screen[y][x] == row[x] && colors[y][x] == ink[x]) ++x;
    if (x == end) return;
    while (screen[y][end-1] == row[end-1] && colors[y][end-1] == ink[end-1]) --end;
    if (graphics) {
        /* The 80th column is outside the ANSI cache but inside the graphics page. */
        cga_draw(WIDTH,y,' ',y == 0 || y == last_row+1 ? BAR : NORMAL);
        for (; x < end; ++x) {
            if (screen[y][x] == row[x] && colors[y][x] == ink[x]) continue;
            screen[y][x] = row[x];
            colors[y][x] = ink[x];
            cga_draw(x, y, row[x] < 128 ? row[x] : (unsigned)letter_from_byte(row[x],doc.code_page), ink[x]);
        }
        return;
    }
    if (direct) {
        unsigned __far *dest = direct + y*80;
        unsigned pair = 0;
        dest[WIDTH] = 0x0720;
        for (; x < end; ++x) {
            unsigned char c = screen[y][x] = row[x];
            colors[y][x] = ink[x];
            if (ink[x] != last) pair = (unsigned)scheme_ink(last = ink[x]) << 8;
            if (c >= 128) c = pc_byte(c);
            dest[x] = pair | c;
        }
        return;
    }
    at(y, x);
    while (x < end) {
        if (ink[x] != last) pen(last = ink[x]);
        colors[y][x] = ink[x];
        emit_cell(screen[y][x] = row[x]);
        ++x;
    }
}

#pragma code_seg("EP_WINDOWS", "FAR_DATA")
/* Repaint cached text without paginating the document or opening
   another window. Graphics modes use their own fixed palettes. */
void recolor(void) {
    int y;
    if (graphics) return;
    for (y=0; y<=hint_row; ++y) {
        saved_row(y);
        memset(screen[y],0,WIDTH);
        paint(y);
    }
    flush();
}

/* Text consoles show a pointer by reversing one cell. The cached screen
   and the keyboard's insertion point are unchanged. */
void pointer(int on) {
    if (graphics) cga_pointer(mouse_x,mouse_y);
    else {
        int color = colors[mouse_y][mouse_x];
        at(mouse_y,mouse_x);
        if (on) color = color == BAR || color == SELECTED ? TITLE : SELECTED;
        pen(color);
        emit_cell(screen[mouse_y][mouse_x]);
        at(cy,1+cx-pan);
        flush();
    }
}

#pragma code_seg()

/* Mark the terminal for restoration outside the signal handler. */
static void stop(int sig) { (void)sig; stopped = 1; }

/* Return the two endpoints of the current selection in reading order. */
uint32_t begin(void) { return mark < pos ? mark : pos; }
/* The end lies just beyond the selected text. */
uint32_t finish(void) { return mark != NONE && mark > pos ? mark : pos; }

/* Map saved attributes to high-contrast text cells. */
static int appearance(unsigned fmt, int *capitals) {
    size_t len;
    const uint8_t *data = format_bytes(LETTER_FORMATS, fmt, &len);
    unsigned look = letter_look(data, len);
    *capitals = look & LOOK_CAPITALS;
    return (look & LOOK_BOLD ? BRIGHT : 0) |
        (look & LOOK_ITALIC ? EMPHASIS : 0) |
        (look & LOOK_STRIKE ? STRIKETHROUGH : 0) |
        (look & LOOK_DOUBLE_UNDERLINE ? DOUBLE_LINE : look & LOOK_UNDERLINE ? UNDER : 0);
}

/* Keep visible note fields and picture anchors reachable. Hidden text
   remains in the piece table even when the screen leaves it out. */
static int omitted(uint32_t at) {
    return at < doc.length && screen_leaves_out(&layout,at,text_byte(&layout.text,at));
}

/* Allow a long run to be interrupted without losing the document. */
static int progress(uint32_t at) {
    (void)at;
    if (cancelled()) lines_hidden_cancelled = 1;
    return !lines_hidden_cancelled;
}

/* Stop at a visible character, respecting the direction of travel. */
static uint32_t visible(uint32_t at, int backwards) {
    PictureLink picture;
    if (!omitted(at) || picture_link(&layout,paragraph_start(&layout.text,at),&picture)) return at;
    while (omitted(at)) {
        if (!(at % HIDDEN_PROGRESS_STEP) && !progress(at)) break;
        if (backwards && at) --at;
        else { backwards = 0; ++at; }
    }
    return at;
}

/* Use the same tab and alignment calculations for cursor motion and display. */
static uint32_t walk(const TextLine *line, int target, int draw) {
    LineWalk step;
    uint32_t p, until = 0, a = begin(), b = finish();
    int x, style = NORMAL, capitals = 0;
    walk_begin(&step, line);
    for (p = line->start; p < line->end; ++p) {
        int ch;
        x = shift+WALK_COLUMN(&step);
        if (!draw && (target >= 0 ? x >= target : p == pos)) break;
        ch = text_byte(&layout.text, p);
        if (layout.hides_hidden && screen_leaves_out(&layout,p,ch)) continue;
        if (draw && x >= pan && x < pan + BODY) {
            int col = 1+x-pan;
            if (p >= until) {
                unsigned format = letter_format_at(&layout.text,p,&until);
                if (doc.shown_sheet) format = shown_letters(doc.shown_sheet,format,line->format);
                style = appearance(format,&capitals);
            }
            int color = style;
            if (p >= a && p < b) color = graphics ? style | SELECTED : SELECTED;
            const char *field = ch < 32 ? field_value(&layout,p,ch) : NULL;
            if (field) label(col,field,color);
            else {
                int shown = ch;
                if (ch == LETTER_COLUMN_BREAK) shown = paged ? ' ' : '|';
                else if (ch == LETTER_NEW_LINE) shown = view_settings.paragraph_marks ? '<' : ' ';
                else if (ch == LETTER_SOFT_HYPHEN) shown = p+1 == line->end ? '-' : ' ';
                else if (ch == LETTER_TAB) shown = view_settings.tabs ? '>' : ' ';
                else if (ch == ' ' && view_settings.spaces) shown = '.';
                else if (capitals && ch >= 'a' && ch <= 'z') shown -= 32;
                else if (ch < 32 || ch == 127) shown = '?';
                row[col] = shown;
                ink[col] = color;
            }
        }
        walk_letter(&layout, &step, p, ch);
    }
    if (draw && view_settings.paragraph_marks && line->last) {
        x = 1+shift+WALK_COLUMN(&step)-pan;
        if (x > 0 && x < WIDTH) label(x,"$",GUIDE);
    }
    if (target < 0 && !draw) cx = shift+WALK_COLUMN(&step);
    if (target >= 0 && p == line->next && p > line->start && !line->final) --p;
    return p;
}

/* Draft, the ruler and hit testing share one origin for all sections. */
static int draft_margin(void) {
    return draft_width < BODY ? (BODY-draft_width)/2 : 0;
}

/* Rows before and after a text line include rules, pictures and spacing.
   Remember the first visible part so a tall paragraph cannot hide the caret. */
static int locate(int changed, uint32_t from) {
    int y, first = body_top;
    uint32_t p;
    if (changed || invalidate) draft_width = widest_section(&doc);
    shift = draft_margin();
    if (top > pos) top = lines_back(&layout,line_containing(&layout,pos),4);
    if (previous[body_top] != top || changed) skip_rows = 0;
    if (!invalidate && previous[body_top] == top) {
        for (y=last_row; y>body_top; --y) {
            p = previous[y];
            if (p <= pos && (!changed || (p < from && starts_paragraph(&layout.text,p)))) {
                while (y > body_top && previous[y-1] == p) --y;
                first = y;
                break;
            }
        }
    }
    p = first == body_top ? top : previous[first];
    for (y = first; y <= last_row; ) {
        current = line_from(&layout,p);
        y += rows_above(&current) - (p == top ? skip_rows : 0);
        if (current.final || pos < current.next || current.next <= p) break;
        y += 1+rows_below(&current);
        p = current.next;
    }
    if (y > last_row || y < body_top) {
        int part = 0;
        TextLine start;
        top = line_containing(&layout,pos);
        current = line_from(&layout,top);
        rows_back(&layout,&top,&part,last_row-body_top-2);
        start = line_from(&layout,top);
        skip_rows = part+rows_above(&start);
        first = body_top;
        /* At the beginning fewer rows may be available than requested. */
        y = body_top-part;
        while (start.start < current.start && !start.final && start.next > start.start) {
            y += 1+rows_below(&start);
            start = line_from(&layout,start.next);
            y += rows_above(&start);
        }
        if (y > last_row || y < body_top) {
            top = current.start;
            skip_rows = rows_above(&current);
            y = body_top;
        }
        invalidate = 1;
    }
    cy = y;
    walk(&current,-1,0);
    if (cx < pan || cx >= pan+BODY) pan = cx < BODY ? 0 : cx-BODY+6;
    return first;
}

/* Keep a single sheet in working memory. The page engine keeps sparse
   starting points for the rest. Release it before a print or file change. */
static void forget_page(void) {
    sheets_free(pages);
    pages = NULL;
    draft.reached.page = 0;
    page = NULL;
    caret = NULL;
    shift = first_row = skip_rows = 0;
    layout.page = 0;
    invalidate = 1;
}

/* A page has its own columns and includes vertical paragraph spacing.
   Keep the insertion point within the visible part of the current page. */
static int page_locate(int changed, uint32_t from, uint32_t behind) {
    static unsigned last;
    int width;
    if (!pages) pages = sheets_begin(&doc);
    else if (changed) sheets_edited(pages,from,behind);
    page = pages ? sheet_with(pages,pos,&caret) : NULL;
    if (!page || !caret || sheets_failed(pages)) {
        forget_page();
        paged = 0;
        message = "No room for this page. Continuing in Draft.";
        return 0;
    }
    if (page->index != last) {
        last = page->index;
        first_row = pan = 0;
    }
    current = piece_line(pages,page,caret);
    layout.page = page->number;
    width = page->section.whole+2*SHEET_EDGE;
    inset = width < BODY ? (BODY-width)/2 : 0;
    shift = inset+caret->left;
    walk(&current,-1,0);
    if (cx < pan || cx >= pan+BODY) pan = cx < BODY ? 0 : cx-BODY+6;
    if (caret->row < first_row) first_row = caret->row > 2 ? caret->row-2 : 0;
    if (caret->row > first_row+last_row-body_top) first_row = caret->row-last_row+body_top;
    cy = body_top+caret->row-first_row;
    return 1;
}

/* Draw only the requested part of a rule, even on a wide sheet. */
static void colored_rule(int left, int width, int ch, int attr) {
    int end = left+width;
    if (left < 1) left = 1;
    if (end > WIDTH) end = WIDTH;
    if (left < end) {
        memset(row+left,ch,end-left);
        memset(ink+left,attr,end-left);
    }
}

/* Borders, frames and note rules share the guide color. */
static void rule_cells(int left, int width, int ch) {
    colored_rule(left,width,ch,GUIDE);
}

/* A section marker describes the columns that follow the break. */
static void section_rule(const TextLine *line, int x, int width) {
    unsigned number, count;
    char title[40], *end;
    int left;
    strcpy(title," Section ");
    section_behind(&doc,line->next,&number,&count);
    end = decimal(title+9,number);
    strcpy(end,": ");
    end = decimal(end+2,count);
    strcpy(end,count == 1 ? " column " : " columns ");
    left = x+(width-(int)strlen(title))/2;
    colored_rule(x,width,205,graphics ? GUIDE : SECTION_RULE);
    if (left >= 1 && left+(int)strlen(title) < WIDTH) label(left,title,graphics ? GUIDE : SECTION_RULE);
}

/* Draw each visible row once. Screen rows never become document bytes. */
static void draft_row(const TextLine *l, int part) {
    int x = 1+shift-pan, width = l->page_width, kind = row_kind(l,part);
    const ParagraphShape *shape = paragraph_shape(&layout,l->format);
    int left = x+shape->border_left, span = width-shape->border_left-shape->border_right;
    if (kind == ROW_BORDER_ABOVE || kind == ROW_BORDER_BELOW) {
        rule_cells(left,span,shape->border_style == BORDER_DOUBLE ? 205 : 196);
    } else if (kind == ROW_NOTES_RULE) rule_cells(x,width/3,196);
    else if (kind == ROW_PICTURE) {
        int start = x+l->left_edge+l->moved;
        if (!part || part == l->picture_rows-1) rule_cells(start,l->picture_width,196);
        else {
            rule_cells(start,1,179);
            rule_cells(start+l->picture_width-1,1,179);
            if (part == 1 && start > 0 && l->picture_width >= 11) label(start+1,"Picture",GUIDE);
        }
    } else if (kind == ROW_TEXT && l->break_kind == SECTION_BREAK)
        section_rule(l,x,draft_width);
    else if (kind == ROW_TEXT && (l->break_kind || (l->has_column_break && l->start == l->end)))
        label(2,l->break_kind ? "--- Page break ---" : "--- Column break ---",graphics ? GUIDE : USER_RULE);
    else if (kind == ROW_TEXT || kind == ROW_BLANK) {
        if (shape->border_sides & SIDE_LEFT) rule_cells(left-1,1,179);
        if (shape->border_sides & SIDE_RIGHT) rule_cells(left+span,1,179);
        if (shape->shading) rule_cells(left,span,176);
        if (!part) walk(l,0,1);
    }
}

/* Columns and floating frames share a terminal row. Build it from the
   sheet's pieces before updating the screen. Never retain rendered pages. */
static void page_row(int y) {
    size_t i;
    int r = y-body_top+first_row, left = 1+inset-pan;
    int width = page->section.whole+2*SHEET_EDGE;
    blank(NORMAL);
    if (r <= page->height+1) {
        int edge = r == 0 || r == page->height+1;
        if (edge) rule_cells(left,width,'-');
        rule_cells(left,1,edge ? '+' : '|');
        rule_cells(left+width-1,1,edge ? '+' : '|');
    }
    for (i=0; i<page->count; ++i) {
        const SheetPiece *piece = &page->pieces[i];
        int x;
        TextLine l;
        if (piece->row != r || ((piece->flags & PIECE_IS_SOURCE) && piece != caret)) continue;
        shift = inset+piece->left;
        x = 1+shift-pan;
        if (piece->kind == ROW_NOTES_RULE) rule_cells(x,piece->width/3,'-');
        if (piece->kind == ROW_BORDER_ABOVE || piece->kind == ROW_BORDER_BELOW)
            rule_cells(x,piece->width,'-');
        if (piece->kind != ROW_TEXT && piece->kind != ROW_PICTURE) continue;
        l = piece_line(pages,page,piece);
        if (piece->kind == ROW_PICTURE) {
            int start = x+l.left_edge+l.moved;
            if (!piece->part || piece->part == l.picture_rows-1)
                rule_cells(start,l.picture_width,'-');
            else {
                rule_cells(start,1,'|');
                rule_cells(start+l.picture_width-1,1,'|');
                if (piece->part == 1 && start > 0 && l.picture_width >= 11)
                    label(start+1,"Picture",GUIDE);
            }
        } else if (l.break_kind || (l.has_column_break && l.start == l.end)) {
            if (l.break_kind == SECTION_BREAK) section_rule(&l,x,piece->width);
            else if (piece == caret) rule_cells(x,piece->width,'=');
        } else {
            const ParagraphShape *shape = paragraph_shape(&layout,l.format);
            if (shape->border_sides & SIDE_LEFT) rule_cells(x+shape->border_left-1,1,'|');
            if (shape->border_sides & SIDE_RIGHT) rule_cells(x+piece->width-shape->border_right,1,'|');
            if (shape->shading) rule_cells(x+shape->border_left,
                piece->width-shape->border_left-shape->border_right,176);
            walk(&l,0,1);
        }
    }
    shift = inset+caret->left;
    paint(y);
}

/* Go through columns in reading order. Each sheet_get can evict the
   previous sheet, so keep only indices while crossing a page boundary. */
static void page_move(int k) {
    int back = k == UP || k == PRIOR;
    int count = k == UP || k == DOWN ? 1 : last_row-body_top;
    int index = caret-page->pieces;
    unsigned number = page->index;
    const Sheet *sheet = page;
    uint32_t place = pos;
    if (goal < 0) goal = cx-shift;
    while (count) {
        const SheetPiece *piece;
        index += back ? -1 : 1;
        if (index < 0 || (size_t)index >= sheet->count) {
            if (back && !number) break;
            number += back ? -1 : 1;
            sheet = sheet_get(pages,number);
            if (!sheet) break;
            index = back ? (int)sheet->count : -1;
            continue;
        }
        piece = sheet->pieces+index;
        if ((piece->flags & (PIECE_HAS_TEXT|PIECE_IS_COPY)) == PIECE_HAS_TEXT) {
            TextLine l = piece_line(pages,sheet,piece);
            shift = inset+piece->left;
            layout.page = sheet->number;
            place = walk(&l,goal+shift,0);
            --count;
        }
    }
    pos = place;
    edit_cursor_moved(&ed);
}

/* Choose the nearest editable piece on the clicked row. */
static uint32_t page_click(int x, int y) {
    const SheetPiece *best = NULL;
    size_t i;
    int closest = 32767;
    for (i=0; i<page->count; ++i) {
        const SheetPiece *piece = page->pieces+i;
        int dx = x-inset-piece->left;
        int distance;
        if (!(piece->flags & PIECE_HAS_TEXT) || piece->row != first_row+y-body_top) continue;
        distance = dx < 0 ? -dx : dx < piece->width ? 0 : dx-piece->width+1;
        if (distance < closest) { best = piece; closest = distance; }
    }
    if (best) {
        TextLine l = piece_line(pages,page,best);
        shift = inset+best->left;
        return walk(&l,x,0);
    }
    return pos;
}

/* Ruler positions are counted from the start of the active column. */
static void ruler_mark(int at, int ch) {
    int x = 1+shift+at-pan;
    if (x > 0 && x < WIDTH) { row[x] = ch; ink[x] = BAR; }
}

/* Draft and Layout share the ribbon, ruler and status lines. */
static void ruler(void) {
    const ParagraphShape *shape = paragraph_shape(&layout,current.format);
    int i;
    blank(GUIDE);
    for (i=1; i<=BODY; ++i) {
        int c = i-1+pan-shift;
        row[i] = c < 1 ? ' ' : c%10 == 0 ? '0'+c/10%10 : c%5 == 0 ? '+' : '-';
    }
    for (i=0; i<shape->tab_count; ++i) {
        int kind = shape->tabs[i].kind;
        ruler_mark(shape->tabs[i].column,kind <= TAB_BAR ? "LCRD|"[kind] : 'T');
    }
    ruler_mark(shape->left,'>');
    if (shape->first) ruler_mark(shape->left+shape->first,'^');
    ruler_mark(current.right_edge,'<');
    paint(body_top-1);
}

static int ruler_click, show_ruler;

/* One stop per undo step. Tab picks up an existing stop, including its
   exact twip position and leader. Arrows move it by tenths of an inch. */
int ruler_tab(int *v) {
    static const char kinds[] = "LCRD";
    TabStop stops[MOST_TAB_STOPS];
    size_t length;
    const uint8_t *bytes = format_bytes(PARAGRAPH_FORMATS,current.format,&length);
    int count = tab_stops(bytes,length,stops);
    int i = -1, x = ruler_click ? ruler_click : cx-shift;
    int first = pan-shift+1, last = pan-shift+BODY-1;
    show_ruler = 1;
    if (ruler_click) {
        int c;
        ruler_click = 0;
        /* Preserve the original kind, leader and sub-cell position. A
           mouse release outside the ruler deletes only a picked stop. */
        ruler_drag = 1;
        do c = mouse_key(); while (c == DRAG);
        ruler_drag = 0;
        if (c != DROP || x < 1) return 0;
        for (i=0; i<count; ++i)
            if (((unsigned)stops[i].place+72)/144 == x) {
                v[TAB_BEFORE] = stops[i].place;
                break;
            }
        if (mouse_y != body_top-1) {
            if (v[TAB_BEFORE] == MIXED) return 0;
            v[TAB_ACTION] = TAB_CLEAR;
            v[TAB_PLACE] = v[TAB_BEFORE];
        } else {
            int dest = mouse_x-1+pan-shift;
            if (dest < 1 || dest > 220 || (dest == x && v[TAB_BEFORE] != MIXED)) return 0;
            v[TAB_ACTION] = TAB_SET;
            v[TAB_PLACE] = dest*144;
            if (v[TAB_BEFORE] == MIXED) v[TAB_KIND] = TAB_LEFT;
        }
        return 1;
    }
    if (first < 1) first = 1;
    if (last < first || count < 0) return 0;
    v[TAB_PLACE] = 0;
    v[TAB_KIND] = TAB_LEFT;
    for (;;) {
        int c;
        const char *kind;
        if (x < first) x = first;
        if (x > last) x = last;
        ruler();
        ruler_mark(x,kinds[v[TAB_KIND]]);
        ink[1+shift+x-pan] = CHOSEN;
        paint(body_top-1);
        c = ask("Arrows Move  Tab Pick  L C R D  Del Clear  Enter Set  Esc Cancel");
        if (c == 27 || c < 0) return 0;
        if (c == 10 || c == 13 || c == DEL || c == 8 || c == 127) {
            v[TAB_ACTION] = c == 10 || c == 13 ? TAB_SET : TAB_CLEAR;
            if (!v[TAB_PLACE]) v[TAB_PLACE] = x*144;
            return 1;
        }
        if ((c == 9 || c == BACK_TAB) && count) {
            int j;
            for (j=0; j<count; ++j) {
                int at;
                i = c == 9 ? (i+1)%count : i <= 0 ? count-1 : i-1;
                at = ((unsigned)stops[i].place+72)/144;
                if (at < first || at > last || stops[i].kind > TAB_DECIMAL) continue;
                v[TAB_BEFORE] = v[TAB_PLACE] = stops[i].place;
                v[TAB_KIND] = stops[i].kind;
                x = at;
                break;
            }
        } else if (c >= 'A' && c < 127 && (kind = strchr(kinds,c & ~32))) {
            v[TAB_KIND] = kind-kinds;
        } else if (c == LEFT || c == RIGHT || c == HOME || c == END) {
            x = c == LEFT ? x-1 : c == RIGHT ? x+1 : c == HOME ? first : last;
            v[TAB_PLACE] = 0;
        }
    }
}

/* Count Draft rows with the upstream page rules, including keeps, breaks,
   spacing and section parity. Keep just 32 starting points. The work
   after a long jump is interruptible even if the cursor is near EOF. */
static void count_draft(int n) {
    PagePoint *p = &draft.reached;
    while (n-- && (!draft.total || !here.page)) {
        TextLine l = line_from(&draft.breaker,p->place);
        int part;
        if (!(draft.lines_since++ % 16)) points[draft.known++ % 32] = *p;
        for (part = -rows_above(&l); part <= rows_below(&l); ++part) {
            pages_enter_row(&draft,&l,part,p);
            if (!part && l.start == current.start) here = *p;
            pages_leave_row(&draft,&l,part,p);
        }
        if (l.final || l.next <= p->place) {
            draft.total = p->page;
            draft.is_settled = 1;
            break;
        }
        p->place = l.next;
    }
}

/* Resume at the nearest known line on a backwards move. */
static void draft_position(int changed) {
    int i;
    if (changed || !draft.reached.page) {
        pages_begin(&draft,&doc);
        memset(points,0,sizeof points);
        here.page = 0;
    }
    if (here.page && here.place == current.start) return;
    here.page = 0;
    if (draft.reached.place > current.start || draft.is_settled) {
        draft.reached.place = draft.reached.used = draft.is_settled = 0;
        draft.reached.page = 1;
        for (i=0; i<32; ++i)
            if (points[i].place <= current.start && points[i].place > draft.reached.place)
                draft.reached = points[i];
    }
    if (draft.reached.place == current.start) count_draft(1);
}

/* Esc may be consumed inside a long sheet pass. Stop the outer loop too. */
static int interrupted;
static int stop_count(void) {
    if (cancelled()) interrupted = 1;
    return interrupted;
}

/* The Layout paginator owns the active sheet. Reacquire it after counting. */
unsigned count_folios(int *complete) {
    if (paged) {
        while (!sheets_all_certain(pages) && !sheets_failed(pages) && !cancelled()) {
            interrupted = 0;
            if (sheets_settle(pages,stop_count) || interrupted) break;
        }
        *complete = sheets_all_certain(pages);
        invalidate = 1;
        return sheets_known(pages);
    }
    while (!draft.total && !cancelled()) count_draft(4);
    *complete = draft.total != 0;
    return draft.total ? draft.total : draft.reached.page;
}

/* A question mark means the idle count hasn't reached that place yet. */
static char *known(char *out, unsigned n) {
    if (n) return decimal(out,n);
    strcpy(out,"?");
    return out+1;
}

/* Keep the positions stable when the total gains another digit. */
static void status(void) {
    char text[STYLE_NAME_ROOM], *end;
    size_t length;
    const uint8_t *bytes = format_bytes(PARAGRAPH_FORMATS,current.format,&length);
    int code = length ? bytes[0] >> 1 : NORMAL_STYLE;
    unsigned folio = paged ? page->number : here.page;
    unsigned total = paged ? sheets_known(pages) : draft.total;
    blank(BAR);
    strcpy(text,"Page ");
    end = known(text+5,folio);
    strcpy(end," of ");
    end = known(end+4,paged && total < folio ? folio : total);
    if (paged && !sheets_all_certain(pages)) strcpy(end,"+");
    label(1,text,BAR);
    if (view_settings.line_numbers) {
        label(20,"| Line",BAR);
        known(text,paged ? caret->row : here.page ? here.used+1 : 0);
        label(27,text,BAR);
        label(33,"Col",BAR);
        decimal(text,cx-shift+1);
        label(37,text,BAR);
    }
    label(43,paged ? "Layout" : "Draft",BAR);
    label(51,"Style",BAR);
    if (code < NORMAL_STYLE || code >= NORMAL_SECTION_STYLE) code = NORMAL_STYLE;
    style_name(code,text);
    if (!*text) decimal(text,code);
    text[13] = 0;
    label(57,"              v",BUTTON);
    label(58,text,BUTTON);
    label(75,graphics == HWVGA ? "H/W" : graphics == VGA ? "VGA" :
             graphics == EGA ? "EGA" : graphics ? "CGA" : "TTY",BAR);
    if (view_settings.status_bar) paint(last_row+1);
    blank(TITLE);
    wide = paged ? page->section.whole+2*SHEET_EDGE : draft_width;
    if (message || !view_settings.horizontal_scroll) wide = 0;
    if (wide > BODY) {
        int x;
        row[0] = '<';
        row[WIDTH-1] = '>';
        for (x=1; x<=BODY; ++x) {
            int col = (x-1)*wide/BODY;
            if (col < pan || col >= pan+BODY) ink[x] = TRACK;
        }
    } else label(1,message ? message : paged ?
        "Esc  Menus    Ctrl+L  Draft    Ctrl+S  Save    Ctrl+F  Search" :
        "Esc  Menus    F1  Keys    Ctrl+S  Save    Ctrl+F  Search",TITLE);
    paint(hint_row);
}

/* The ampersand marks the keyboard shortcut. A dash separates groups. */
/* Pack labels and help in the far segment without fixed-width padding.
   Each menu expands once for its command IDs and once for its strings. */
#define ACTION(label,action,hint) action,
#define CAPTION(label,action,hint) label "\0" hint "\0"
#define MENU_ROWS(name,rows) \
    static const int __far name##_actions[] = {rows(ACTION)}; \
    static const char __far name##_text[] = rows(CAPTION)

#define FILE_ROWS(X) \
    X("&New\tCtrl+N",14,"Starts a new, empty document") \
    X("&Open...\tCtrl+O",15,"Open a document") \
    X("&Save\tCtrl+S",19,"Save changes") \
    X("Save &As...\tCtrl+W",23,"Save under a new name") \
    X("Save as P&DF...",PDF_EXPORT,"Export pages as PDF") \
    X("-",0,"") \
    X("&Print...",PRINT_DEVICE,"Send plain text to a port") \
    X("Print to &File...",PRINT_FILE,"Paginated PRN text") \
    X("Print Pre&view\tCtrl+P",16,"Preview pages") \
    X("Printer Set&up...",PRINTER_SETUP,"PDF or TTY fonts and widths") \
    X("-",0,"") \
    X("E&xit\tCtrl+Q",17,"Quit the editor")
MENU_ROWS(file,FILE_ROWS);

#define EDIT_ROWS(X) \
    X("&Undo\tCtrl+Z",26,"Undo a change") \
    X("Re&do\tCtrl+Y",25,"Redo a change") \
    X("-",0,"") \
    X("Cu&t\tCtrl+X",24,"Cut selection") \
    X("&Copy\tCtrl+C",3,"Copy selection") \
    X("&Paste\tCtrl+V",22,"Paste clipboard") \
    X("Select &All\tCtrl+A",1,"Select all text") \
    X("&Mark\tF8",MARK_TEXT,"Toggle selection") \
    X("-",0,"") \
    X("&Search...\tCtrl+F",6,"Find text") \
    X("Find &Next\tF3",FIND_NEXT,"Repeat search") \
    X("Find Pre&vious",FIND_PREVIOUS,"Reverse search") \
    X("&Replace...\tCtrl+R",18,"Find and replace") \
    X("Replace A&ll...",REPLACE_ALL,"Replace every match") \
    X("Search &Options...",SEARCH_OPTIONS,"Case, whole words, direction") \
    X("&Go To...\tCtrl+G",GO_PAGE,"Page, section, paragraph or note") \
    X("Go to &Bookmark...",GOTO_MARK,"Jump to a name")
MENU_ROWS(edit,EDIT_ROWS);

#define VIEW_ROWS(X) \
    X("&Layout\tCtrl+L",TOGGLE_LAYOUT,"Edit in page columns") \
    X("&Printed Line Breaks",BREAKS,"Use PDF widths") \
    X("&Ruler",SHOW_RULER,"Show tab stops") \
    X("Ri&bbon",RIBBON_SWITCH,"Show current format") \
    X("&Status Bar",STATUS_SWITCH,"Show cursor position") \
    X("Show &Marks\tF7",SHOW_ALL,"Reveal marks and hidden text") \
    X("Pr&eferences...",VIEW_OPTIONS,"Display and colors")
MENU_ROWS(view,VIEW_ROWS);

#define INSERT_ROWS(X) \
    X("&Break...",CHOOSE_BREAK,"Page, column or section") \
    X("Foot&note",FOOTNOTE,"Add a footnote") \
    X("&File...",FILE_INSERT,"Insert at cursor") \
    X("Book&mark...",BOOKMARK,"Name a place") \
    X("&Delete Bookmark...",REMOVE_MARK,"Remove a name") \
    X("Page N&umbers...",PAGE_NUMBERS,"Number pages") \
    X("-",0,"") \
    X("&Annotation...",ANNOTATION,"Add a comment") \
    X("&Picture...",PICTURE,"Link a picture") \
    X("Charact&er...\tCtrl+E",5,"Pick a character") \
    X("-",0,"") \
    X("Inde&x Entry...",MARK_ENTRY,"Mark an entry") \
    X("&Index...",MAKE_INDEX,"Build or update index") \
    X("&Heading...",HEADING,"Mark a heading") \
    X("Table of &Contents...",MAKE_TOC,"Build or update contents")
MENU_ROWS(insert,INSERT_ROWS);

#define FORMAT_ROWS(X) \
    X("&Character...",FONT,"Font, size and effects") \
    X("&Font\tF2",PICK_FONT,"Choose font") \
    X("&Size\tF4",PICK_SIZE,"Choose size") \
    X("-",0,"") \
    X("&Paragraph...",PARAGRAPH,"Alignment, indents, spacing") \
    X("&Tabs...",TABS,"Stops and leaders") \
    X("Tabs on R&uler\tF6",RULER,"Move stops") \
    X("&Borders...",BORDER,"Borders and shading") \
    X("-",0,"") \
    X("S&ection...",COLUMNS,"Columns and breaks") \
    X("&Margins...",MARGINS,"Paper and margins") \
    X("&Header/Footer...",HEADER,"Running text") \
    X("P&osition...",FRAME,"Position a frame") \
    X("-",0,"") \
    X("&Define Styles...",DEFINE_STYLE,"Edit a copy of a sheet") \
    X("&Record Style...",RECORD_STYLE,"Capture this format") \
    X("App&ly Style...",APPLY_STYLE,"Use a style") \
    X("&Attach Style Sheet...",ATTACH,"Link a sheet") \
    X("Detach Sheet (&X)",DETACH,"Unlink sheet")
MENU_ROWS(format,FORMAT_ROWS);

#define UTILITIES_ROWS(X) \
    X("&Word Count",WORD_COUNT,"Page and word totals") \
    X("Overt&ype\tIns",OVERTYPE,"Toggle overtype") \
    X("-",0,"") \
    X("Go to &Paragraph",GO_PARA,"Jump by paragraph") \
    X("Go to &Line...",GO_LINE,"Jump by Draft line") \
    X("&Note Link",OTHER_END,"Visit mark or note") \
    X("&Top",TOP,"Document start") \
    X("&Bottom",BOTTOM,"Document end") \
    X("Previous W&ord",PREV_WORD,"Back a word") \
    X("Next Wor&d",NEXT_WORD,"Ahead a word") \
    X("Previous Pa&ragraph",PREV_PARA,"Back a paragraph") \
    X("Ne&xt Paragraph",NEXT_PARA,"Ahead a paragraph") \
    X("-",0,"") \
    X("Align Le&ft",FLUSH_LEFT,"Align left") \
    X("&Center",CENTER,"Center text") \
    X("Align R&ight",FLUSH_RIGHT,"Align right") \
    X("&Justify",JUSTIFY,"Align both edges")
MENU_ROWS(utilities,UTILITIES_ROWS);

#define HELP_ROWS(X) \
    X("&Keys...\tF1",HELP,"Key reference") \
    X("&Manual...",MANUAL,"Read the manual") \
    X("&About Electric Platen...",ABOUT,"Program details")
MENU_ROWS(help,HELP_ROWS);

#define PANEL(name) {name##_actions,name##_text,sizeof name##_actions / sizeof(int)}
static const struct {
    const int __far *actions;
    const char __far *text;
    unsigned count;
} commands[] = {
    PANEL(file), PANEL(edit), PANEL(view), PANEL(insert), PANEL(format), PANEL(utilities), PANEL(help)
};
enum { MENUS = sizeof commands / sizeof *commands };
static const unsigned char columns[] = {2,9,16,23,32,41,74};

/* Estimate visible bytes from the row starts. The same bounded scale
   works for tall Layout sheets without paginating the rest of the file. */
static void scroll_bar(void) {
    int track = last_row-body_top-1, y, length;
    uint32_t size = doc.length, first = top, visible;
    if (paged) {
        first = page->top + first_row;
        size = page->top + page->height + 2;
        visible = track+2;
    } else {
        visible = previous[last_row] == NONE ? size-first : previous[last_row]-first;
    }
    while (size > 0xffffffUL) { size >>= 4; first >>= 4; visible >>= 4; }
    length = size && visible < size ? 1 + (int)(visible*(track-1)/size) : 0;
    thumb = body_top+1;
    if (size > visible) {
        if (first > size-visible) first = size-visible;
        thumb += (int)(first*(track-length)/(size-visible));
    }
    thumb_end = thumb+length;
    for (y=body_top+1; y<last_row; ++y)
        if (colors[y][WIDTH-1] != (y >= thumb && y < thumb_end ? TITLE : TRACK)) {
            saved_row(y);
            paint(y);
        }
}

/* Draw only the visible draft. No full-document or per-paragraph allocation. */
void display(void) {
    int y, values[LETTER_PROPERTIES];
    static uint32_t old_size;
    static int old_pan, selected, painted, old_first, initial = 1;
    static unsigned old_page;
    int refresh;
    TextLine line;
    int part = 0;
    uint32_t p, from = 0, behind = 0;
    int changed = edit_changes(&ed, &from, &behind);
    int old_shift = shift;
    int first;
    body_top = 2 + view_settings.ribbon;
    last_row = hint_row - 1 - view_settings.status_bar;
    first = body_top;
    if (!paged || !page_locate(changed,from,behind)) first = locate(changed,from);
    if (!paged) draft_position(changed);
    if (old_shift != shift || old_pan != pan || selected || mark != NONE) invalidate = 1;
    refresh = invalidate || changed || (paged && (old_page != page->index || old_first != first_row));
    if (painted && refresh) {
        memset(screen,0,sizeof screen);
        painted = 0;
        invalidate = 1;
    }
    /* Use the hardware page only during the first full paint. All
       subsequent updates and cursor movements go through the tty. */
    if (initial && !graphics) {
        initial = 0;
        if (local_pc == 1) direct = text_acquire();
        if (!direct) send_text("\033[0m\033[2J");
    }
    edit_letter_values(&ed, pos, pos, values);
    blank(BAR);
    label(2,"File   Edit   View   Insert   Format   Utilities",BAR);
    label(74,"Help",BAR);
    for (y=0; y<MENUS; ++y) ink[columns[y]] = HOT;
    paint(0);
    if (view_settings.ribbon) {
        blank(RIBBON);
        if (!doc.text_form) {
            char size[16];
            int font = values[FONT_NUMBER], align = paragraph_shape(&layout,current.format)->alignment;
            label(2,"Font",RIBBON);
            label(8,"             v",BUTTON);
            label(9,font_label(font,size),BUTTON);
            label(25,"Size",RIBBON);
            label(31,"          v",BUTTON);
            points_write(size, values[SIZE_HALF_POINTS] * 10);
            label(32,size,BUTTON);
            for (y=0; y<7; ++y) {
                int x = y<4 ? 52+3*y : 66+4*(y-4);
                int on = y<4 ? align == y : y==4 ? values[BOLD] : y==5 ? values[ITALIC] :
                         values[UNDERLINE] || values[DOUBLE_UNDERLINE];
                label(x,"   ",on ? CHOSEN : BUTTON);
                row[x+1] = "<+>=BIU"[y];
            }
        }
        label(44,doc.text_form ? "Text" : "DOC",RIBBON);
        if (values[HIDDEN] == 1) label(48,"H",CHOSEN);
        if (mark != NONE) label(44,"Mark",CHOSEN);
        else if (overtype) label(44,"OVR",CHOSEN);
        paint(1);
    }
    if (show_ruler) ruler();
    else {
        const char *name = strrchr(path,'/');
        int x;
        name = name ? name+1 : *path ? path : "Untitled";
        if (strlen(name)>68) name += strlen(name)-68;
        x = (WIDTH-strlen(name))/2;
        blank(TITLE);
        label(x,name,TITLE);
        if (edit_unsaved(&ed)) row[x+strlen(name)+1] = '*';
        label(76," x ",CLOSE);
        paint(body_top-1);
    }
    /* When a paragraph stops moving, later rows still have the same contents.
     * Never reuse an old row across a selection change, pan or open menu. */
    if (invalidate) first = body_top;
    p = first == body_top ? top : previous[first];
    if (!paged && p != NONE) {
        line = line_from(&layout,p);
        part = (p == top ? skip_rows : 0)-rows_above(&line);
    }
    for (y = first; y <= last_row; ++y) {
        uint32_t old = previous[y];
        int old_part = previous_part[y];
        if (paged) { page_row(y); continue; }
        previous[y] = p;
        previous_part[y] = part;
        if (!invalidate && old_part == part) {
            if (p == NONE && old == NONE) continue;
            if (p != NONE && old != NONE) {
                if (!changed && p == old) break;
                if (changed && p > doc.length-behind && old_size-old == doc.length-p &&
                    starts_paragraph(&layout.text,p)) {
                    for (++y; y<=last_row; ++y)
                        if (previous[y] != NONE) previous[y] = doc.length-(old_size-previous[y]);
                    break;
                }
            }
        }
        blank(NORMAL);
        if (p != NONE) {
            draft_row(&line,part);
            if (++part > rows_below(&line)) {
                if (line.final || line.next <= p) p = NONE;
                else {
                    p = line.next;
                    line = line_from(&layout,p);
                    part = -rows_above(&line);
                }
            }
        }
        paint(y);
    }
    if (view_settings.vertical_scroll) scroll_bar();
    if (paged && graphics && refresh) {
        painted = layout_pictures(pages,page,first_row,body_top,last_row,1+inset-pan,path);
        old_page = page->index;
        old_first = first_row;
    }
    old_pan = pan;
    selected = mark != NONE;
    old_size = doc.length;
    invalidate = 0;
    status();
    if (direct) {
        direct = NULL;
        if (!text_release()) {
            /* ELKS restored the old page. Replay the cached rows through
               the tty, clearing the uncached last column as well. */
            send_text("\033[0m\033[2J");
            recolor();
        }
    }
    if (!graphics) at(cy, 1+cx-pan);
    flush();
}

/* Leave room in the third code block for a fragmented ELKS console.
   Keep dialogs, file commands and navigation beside the forms and preview. */
#pragma code_seg("EP_WINDOWS", "FAR_DATA")

/* Skip whitespace and punctuation together. CR LF therefore remains
   indivisible even when it is surrounded by tabs and spaces. */
static int word_byte(uint32_t place) {
    int c = text_byte(&layout.text,place);
    return c >= 128 || (c >= '0' && c <= '9') || c == '_' || ((c|32) >= 'a' && (c|32) <= 'z');
}

/* Positions just across a paragraph mark skip both bytes. */
static void move_to(int k) {
    uint32_t p = pos, size = doc.length;
    int vertical = k == UP || k == DOWN || k == PRIOR || k == NEXT;
    if (vertical && paged) { page_move(k); return; }
    if (vertical) {
        uint32_t start = current.start;
        int count = k == UP || k == DOWN ? 1 : last_row-body_top;
        TextLine line;
        if (goal < 0) goal = cx;
        if (k == UP || k == PRIOR) {
            if (!start) return;
            start = lines_back(&layout, start, count);
        } else {
            line = current;
            if (line.final) return;
            while (count-- && !line.final && line.next > start) {
                start = line.next;
                line = line_from(&layout, start);
            }
        }
        line = line_from(&layout, start);
        p = walk(&line, goal, 0);
    } else {
        goal = -1;
        if (k == PREV_WORD) {
            while (p && !word_byte(p-1)) --p;
            while (p && word_byte(p-1)) --p;
        } else if (k == NEXT_WORD) {
            while (p < size && word_byte(p)) ++p;
            while (p < size && !word_byte(p)) ++p;
        } else if (k == PREV_PARA && p) {
            uint32_t start = paragraph_start(&layout.text,p);
            p = p == start ? paragraph_start(&layout.text,p-1) : start;
        } else if (k == NEXT_PARA) p = paragraph_next(&layout.text,p);
        else if (k == LEFT && p) {
            --p;
            if (p && text_byte(&layout.text,p) == LETTER_LF && text_byte(&layout.text,p-1) == LETTER_CR) --p;
        } else if (k == RIGHT && p < size) {
            if (text_byte(&layout.text,p) == LETTER_CR && text_byte(&layout.text,p+1) == LETTER_LF) ++p;
            ++p;
        } else if (k == HOME) p = current.start;
        else if (k == END) p = walk(&current, 32767, 0);
        else if (k == TOP) p = top = 0;
        else if (k == BOTTOM) p = size;
    }
    if (layout.hides_hidden && p < pos && !vertical && k != HOME && k != TOP)
        p = visible(p,1);
    pos = p > size ? size : p;
    edit_cursor_moved(&ed);
}

/* Jump without walking through intervening screens. */
void jump_to(uint32_t place) {
    pos = place;
    mark = NONE;
    goal = -1;
    edit_cursor_moved(&ed);
    top = lines_back(&layout, line_containing(&layout, pos), 4);
    invalidate = 1;
}

/* Use the message row for one-key questions, keeping the selection visible. */
int ask(const char *question) {
    blank(BAR);
    label(1, question, BAR);
    paint(hint_row-1);
    if (!view_settings.status_bar) invalidate = 1;
    flush();
    return key();
}

/* Window edges use CP437 glyphs also present in code page 850. */
static void shadow(int y, int left, int width) {
    saved_row(y);
    memset(row+left,' ',width);
    memset(ink+left,SHADOW,width);
    paint(y);
}

/* Explanations temporarily replace the shortcut row. */
void dialog_hint(const char *hint) {
    blank(TITLE);
    label(0,hint,TITLE);
    paint(hint_row);
    flush();
}

/* Use the screen cache, never a second copy of a window or its background. */
void dialog_title(int y, const char *name) {
    saved_row(y);
    memset(row+11,' ',58);
    memset(ink+11,ACTIVE,58);
    label(13,name,ACTIVE);
    paint(y);
    invalidate = 1;
}

/* Vertical frame, right shadow and a clean interior for each new row. */
static void panel(int y) {
    saved_row(y);
    memset(row+11,' ',60);
    memset(ink+11,BAR,58);
    ink[69] = ink[70] = SHADOW;
    row[11] = row[68] = 179;
    ink[11] = ink[68] = EDGE;
    invalidate = 1;
}

/* Leave separate hit rows for foreground and background on a serial
   mouse. Only the text console has adjustable PC color pairs. */
void swatches(int part) {
    int i,y;
    dialog_title(1,"PC colors    Ink / Paper");
    for (y=2; y<=3; ++y) {
        panel(y);
        label(14,y == 2 ? "Ink" : "Paper",BAR);
        for (i=0; i<(y == 2 ? 16 : 8); ++i) {
            int x = 30+2*i;
            row[x] = (y == 2 ? 'a' : 'A')+i;
            if (!graphics) {
                row[x+1] = 219;
                ink[x] = ink[x+1] = SWATCH+i;
            }
        }
        if (!graphics && y == 3) label(50," Aa Sample ",SWATCH+16+part);
        paint(y);
    }
}

/* List entries highlight the complete row. */
void overlay(int y, const char *left, const char *right, int chosen) {
    int attr = chosen ? ACTIVE : BAR;
    panel(y);
    memset(ink+13,attr,54);
    label(14,left,attr);
    if (right) label(42,right,attr);
    paint(y);
}

/* Two compact panes share one frame without buffering a directory. */
void file_row(int y, int x, const char *folder, const char *name, const char *size, const char *date) {
    panel(y);
    memset(ink+13,BUTTON,16);
    memset(ink+30,BUTTON,37);
    if (x) memset(ink+x,ACTIVE,x == 13 ? 16 : 37);
    label(14,folder,x == 13 ? ACTIVE : BUTTON);
    label(31,name,x == 30 ? ACTIVE : BUTTON);
    label(46,size,x == 30 ? ACTIVE : BUTTON);
    label(57,date,x == 30 ? ACTIVE : BUTTON);
    paint(y);
}

/* Character and paragraph forms share the DOS checkbox and field layout. */
void dialog_field(int y, const char *name, const char *value, int active, int kind) {
    int attr = active ? ACTIVE : BAR;
    panel(y);
    if (kind == 2) {
        label(15,"[ ] ",attr);
        row[16] = !*value ? '-' : *value == 'Y' ? 'X' : ' ';
        label(19,name,attr);
    } else {
        label(14,name,BAR);
        memset(ink+42,attr,23);
        label(42,value,attr);
        if (kind) row[64] = 'v';
    }
    paint(y);
}

/* A button row, a bottom rule, then the two-cell offset drop shadow. */
void dialog_end(int y, const char *hint) {
    panel(y);
    label(42,"[  OK  ]",RIBBON);
    label(54,"[ Cancel ]",BUTTON);
    paint(y);
    panel(y+1);
    memset(row+12,196,56);
    memset(ink+12,EDGE,56);
    row[11] = 192; row[68] = 217;
    paint(y+1);
    shadow(y+2,13,58);
    dialog_hint(hint);
}

/* A small scrolling input field in all displays. Typing replaces the
   suggested value. Arrow keys start editing it instead. */
int field_input(int y, int left, int width, char *text, int capacity, int form) {
    int n = strlen(text), at_char = n, fresh = n != 0 && form != 3 && form != 7, first = 0;
    for (;;) {
        int k, x, length;
        if (at_char < first) first = at_char;
        if (at_char >= first + width) first = at_char - width + 1;
        saved_row(y);
        length = n - first;
        if (length > width) length = width;
        memset(row+left, ' ', width);
        for (x=0; x<length; ++x) {
            int c = (unsigned char)text[first+x];
            row[left+x] = c >= 32 && (c <= 126 || form == 5) ? c : '?';
        }
        memset(ink+left, fresh ? ACTIVE : BUTTON, width);
        paint(y);
        x = left + at_char - first;
        if (graphics) cga_cursor(x, y);
        else at(y, x);
        flush();
        k = mouse_key();
        if (graphics) cga_cursor(x, y);
        if (k == CLICK) {
            if (form >= 6 && mouse_y != y) return CLICK;
            if (form != 1 && form != 4) {
                if (mouse_y == 12 && mouse_x >= 42 && mouse_x < 64) return mouse_x < 52;
                if (mouse_y != y) continue;
            }
            if (mouse_y != y) return CLICK;
            at_char = mouse_x-left+first;
            if (at_char < 0) at_char = 0;
            if (at_char > n) at_char = n;
            fresh = 0;
            continue;
        }
        if (k < 0 || k == 27) return 0;
        if (k == 13 || k == 10) return 1;
        if (form >= 6 && (k == PICK_FONT || k == DOWN || k == BACK_TAB)) return k;
        if (k == BACK_TAB && (form == 1 || form == 4)) return UP;
        if (form == 4 && fresh && (k == LEFT || k == RIGHT || k == ' ')) return k;
        if (((form == 1 || form == 4) && (k == UP || k == DOWN)) || (form && form != 5 && k == 9)) return k;
        if (k == CTRL('U') || (fresh && (k == 8 || k == 127 || k == DEL))) {
            text[0] = 0;
            n = at_char = 0;
        } else if (k == LEFT && at_char) --at_char;
        else if (k == RIGHT && at_char < n) ++at_char;
        else if (k == HOME) at_char = 0;
        else if (k == END) at_char = n;
        else if ((k == 8 || k == 127) && at_char) {
            memmove(text + at_char - 1, text + at_char, n - at_char + 1);
            --at_char;
            --n;
        } else if (k == DEL && at_char < n) {
            memmove(text + at_char, text + at_char + 1, n - at_char);
            --n;
        } else if ((k >= 32 && k < 127) || (form == 5 && k >= 128 && k <= 255)) {
            if (fresh) { n = at_char = 0; text[0] = 0; }
            if (n + 1 < (int)capacity) {
                memmove(text + at_char + 1, text + at_char, n - at_char + 1);
                text[at_char++] = k;
                ++n;
            }
        }
        fresh = 0;
    }
}

/* Single-field prompts use the same buttons as formatting forms. */
int entry(const char *caption, char *text, unsigned capacity, int form) {
    dialog_title(8,caption);
    overlay(9,"",NULL,0);
    overlay(10,"",NULL,0);
    overlay(11,"",NULL,0);
    dialog_end(12,"Enter  OK      Esc  Cancel");
    return field_input(10,16,47,text,capacity,form);
}

/* Keep paths, numeric choices and DOC metadata ASCII. */
int prompt(const char *caption, char *text, unsigned capacity) {
    return entry(caption,text,capacity,0);
}

/* Search terms may use the document's full code page. */
int query_prompt(const char *caption, char *text, unsigned capacity) {
    return entry(caption,text,capacity,5);
}

/* Match the titles, leaving blank space before Help inactive. */
static int heading(void) {
    int m = MENUS-1;
    while (m && mouse_x < columns[m]-1) --m;
    return m;
}

/* Grey unavailable operations but leave their explanations reachable. */
static int unavailable(int action) {
    if (action == CTRL('Z')) return ed.done == NO_CHANGE;
    if (action == CTRL('Y')) return ed.redo == NO_CHANGE;
    if (action == CTRL('X') || action == CTRL('C')) return begin() == finish();
    if (action == CTRL('V')) return !edit_can_paste();
    if (action == DETACH) return !*doc.style_sheet;
    if (action == APPLY_STYLE) return !doc.shown_sheet;
    return doc.text_form && ((action >= FONT && action <= PAGE_NUMBERS) ||
        action == PAGE || action == CHOOSE_BREAK || action == RECORD_STYLE || action == PICK_FONT ||
        action == PICK_SIZE || action == RULER || action == DEFINE_STYLE || action == ATTACH);
}

/* Checked items follow the view, including keyboard changes. */
static int checked(int action) {
    switch (action) {
    case TOGGLE_LAYOUT: return paged;
    case BREAKS: return !typewriter;
    case SHOW_RULER: return show_ruler;
    case RIBBON_SWITCH: return view_settings.ribbon;
    case STATUS_SWITCH: return view_settings.status_bar;
    case SHOW_ALL: return view_settings.paragraph_marks && view_settings.tabs &&
                          view_settings.spaces && view_settings.hidden_text;
    case OVERTYPE: return overtype;
    default: return 0;
    }
}

/* Align accelerator names independently of label length. The longest
   panel must leave the last CGA row available for its command hint. */
static int menu(int m) {
    static const unsigned char widths[] = {25,25,25,26,28,25,29};
    int i = 0;
    for (;;) {
        int j, n = 0, c, col = columns[m]-1, x, width = widths[m];
        const int __far *actions = commands[m].actions;
        const char __far *names[ROWS];
        const char __far *scan = commands[m].text;
        char hint[WIDTH];
        if (col > WIDTH-width-3) col = WIDTH-width-3;
        saved_row(0);
        for (x=columns[m]; x<WIDTH && row[x]!=' '; ++x) ink[x] = ACTIVE;
        paint(0);
        while (n < commands[m].count && n < ROWS) {
            names[n] = scan;
            while (*scan++) {}
            if (n == i) {
                for (x=0; x<WIDTH-1 && scan[x]; ++x) hint[x] = scan[x];
                hint[x] = 0;
            }
            while (*scan++) {}
            ++n;
        }
        for (j = 0; j < n; ++j) {
            int action = actions[j], disabled = unavailable(action);
            int attr = j == i ? ACTIVE : disabled ? DIMMED : BAR;
            const char __far *name = names[j];
            saved_row(j+1);
            memset(row+col,action ? ' ' : 196,width);
            memset(ink+col,action ? attr : EDGE,width);
            if (j) {
                memset(row+col+width,' ',2);
                memset(ink+col+width,SHADOW,2);
            }
            if (checked(action)) row[col+1] = 250;
            if (action) for (x=col+3; *name; ++x) {
                if (*name == '\t') {
                    int len = 0;
                    ++name;
                    while (name[len]) ++len;
                    x = col+width-1-len;
                }
                if (*name == '&') {
                    if (j != i && !disabled) ink[x] = HOT;
                    ++name;
                }
                row[x] = *name++;
            }
            paint(j+1);
        }
        shadow(n+1,col+2,width);
        invalidate = 1;
        dialog_hint(hint);
        if (!graphics) at(i+1, col);
        flush();
        c = mouse_key();
        if (c == DRAG) continue;
        if (c == CLICK) {
            if (mouse_y == 0) {
                m = heading();
                i = 0;
                display();
                continue;
            }
            if (mouse_x < col || mouse_x >= col+width || mouse_y < 1 || mouse_y > n) return 0;
            i = mouse_y-1;
            c = 13;
        }
        if (c < 0 || c == 27 || c == MENU) return 0;
        if (c == 13 || c == 10) return unavailable(actions[i]) ? 0 : actions[i];
        if (c == HOME || c == END) i = c == HOME ? 0 : n-1;
        else if (c == UP || c == DOWN) {
            do i = (i + (c == UP ? n-1 : 1)) % n; while (!actions[i]);
        } else if (c == LEFT || c == RIGHT) {
            m = (m + (c == LEFT ? MENUS-1 : 1)) % MENUS;
            i = 0;
            display();
        } else if (c > 0 && c < 27) return c;
        else for (j = 0; j < n; ++j) {
            const char __far *p = names[j];
            while (*p && *p != '&') ++p;
            if (*p && (p[1] | 32) == (c | 32)) return unavailable(actions[j]) ? 0 : actions[j];
        }
    }
}

/* Keep the current, possibly fractional size among the common choices.
   Consume typed input here until accepted or cancelled, as in DOS. */
static int drop_list(int face, int value) {
    static const unsigned char usual[] = {16,18,20,22,24,28,32,36,40,48,56,72,96,144};
    unsigned char sizes[sizeof usual+1];
    char typed[6] = "";
    int count = 0, x = face ? 8 : 31, width = face ? 14 : 11;
    int i, active = 0, length = 0;
    if (face) {
        count = tty_fonts ? 1 : 3;
        if (value >= 0 && (value%8 || value >= count*8)) active = count++;
        else if (value > 0) active = value/8;
        for (i=0; i<count; ++i) sizes[i] = i == active && value >= 0 ? value : i*8;
    } else {
        for (i=0; i<sizeof usual && usual[i]<value; ++i) sizes[count++] = usual[i];
        active = count;
        if (value > 0 && (i == sizeof usual || value != usual[i])) sizes[count++] = value;
        while (i < sizeof usual) sizes[count++] = usual[i++];
    }
    invalidate = 1;
    for (;;) {
        int k;
        if (!face) {
            char text[12];
            saved_row(1);
            memset(row+x,' ',width);
            memset(ink+x,BUTTON,width);
            points_write(text,sizes[active]*10);
            label(x+1,length ? typed : text,BUTTON);
            row[x+width-1] = 'v';
            paint(1);
        }
        for (i=0; i<count; ++i) {
            int color = i == active && !length ? ACTIVE : BAR;
            char text[12];
            saved_row(i+2);
            memset(row+x,' ',width);
            memset(ink+x,color,width);
            if (!face) points_write(text,sizes[i]*10);
            label(x+1,face ? font_label(sizes[i],text) : text,color);
            paint(i+2);
        }
        shadow(count+2,x+2,width);
        dialog_hint(face ? "Up/Down  Choose    Enter  Use it    Esc  Cancel" :
                    "Up/Down  Choose    Enter  Use it    Esc  Cancel    Or type a size");
        if (!graphics) at(length ? 1 : active+2,length ? x+length+1 : x);
        flush();
        k = mouse_key();
        if (k < 0 || k == 27) return MIXED;
        if (k == CLICK) {
            if (mouse_x < x || mouse_x >= x+width || mouse_y < 2 || mouse_y >= count+2) return MIXED;
            active = mouse_y-2;
            length = 0;
        } else if (k == 10 || k == 13 || k == 9 || (k == ' ' && !length)) {
            if (length) {
                int size;
                if (font_size_value(typed,&size)) return size;
                continue;
            }
        } else {
            if (k == HOME || k == PRIOR) active = 0;
            else if (k == END || k == NEXT) active = count-1;
            else if (k == UP && active) --active;
            else if (k == DOWN && active+1<count) ++active;
            else if (face) {
                char text[16];
                for (i=0; i<count; ++i)
                    if ((font_label(sizes[i],text)[0]|32) == (k|32)) active = i;
            } else if ((k == 8 || k == 127) && length) { typed[--length] = 0; continue; }
            else if (k != UP && k != DOWN) {
                if (((k >= '0' && k <= '9') || k == '.') && length < 5) {
                    typed[length++] = k;
                    typed[length] = 0;
                }
                continue;
            }
            length = 0;
            continue;
        }
        return sizes[active];
    }
}

/* Apply only the requested property. Plain text cannot store formatting. */
static int style(int k, uint32_t a, uint32_t b) {
    int values[MOST_PROPERTIES], i;
    if (doc.text_form) { message = "Formatting needs a Word for DOS .doc file."; return 0; }
    for (i = 0; i < MOST_PROPERTIES; ++i) values[i] = MIXED;
    if (k >= CENTER && k <= JUSTIFY) {
        values[ALIGNMENT] = k == CENTER ? ALIGN_CENTER : k == FLUSH_LEFT ? ALIGN_LEFT :
                            k == FLUSH_RIGHT ? ALIGN_RIGHT : ALIGN_JUSTIFIED;
        return edit_format_paragraphs(&ed, pos, a, b, values);
    } else {
        int old[LETTER_PROPERTIES], prop = k == 2 ? BOLD : k == 20 ? ITALIC :
            k == 11 ? STRIKE : k == 4 ? DOUBLE_UNDERLINE : UNDERLINE;
        edit_letter_values(&ed, a, (k == PICK_FONT || k == PICK_SIZE) && b > a ? a+1 : b, old);
        if (k == PICK_FONT || k == PICK_SIZE) {
            prop = k == PICK_FONT ? FONT_NUMBER : SIZE_HALF_POINTS;
            values[prop] = drop_list(k == PICK_FONT,old[prop]);
            if (values[prop] == MIXED) return EDIT_NOTHING;
        } else {
            values[prop] = old[prop] != 1;
            if (values[prop] && prop == UNDERLINE) values[DOUBLE_UNDERLINE] = 0;
            if (values[prop] && prop == DOUBLE_UNDERLINE) values[UNDERLINE] = 0;
        }
        return edit_format_letters(&ed, pos, a, b, values);
    }
}

/* Match a file extension without assuming a case-insensitive filesystem. */
static int extension(const char *name, const char *ext) {
    const char *s = strrchr(name, '.');
    if (!s) return 0;
    while (*ext) if (!*++s || (*s | 32) != *ext++) return 0;
    return !s[1];
}

/* An explicit yes is required for overwrite or format loss. */
static int confirm(const char *question) {
    int k = ask(question);
    return k == 'y' || k == 'Y';
}

/* A bad read must never become a shorter, successfully saved document. */
static int save_file(int as) {
    char name[PATH_CAP];
    int old_form = doc.text_form, text = old_form != 0;
    struct stat st;
    strcpy(name, path);
    if (as || !*name) {
        if (!file_prompt("Save As (.doc/.txt)",name,&text)) return 0;
        if (strcmp(name,path)) {
            const char *base = strrchr(name,'/');
            base = base ? base+1 : name;
            if (!*base || !strcmp(base,".") || !strcmp(base,"..")) {
                message = "Choose a regular file.";
                return 0;
            }
            if (!strchr(base+1,'.')) {
                if (strlen(name)+5 > sizeof name) { message = "Path is too long."; return 0; }
                strcat(name,text ? ".txt" : ".doc");
            }
        }
        if (!stat(name, &st)) {
            if (!S_ISREG(st.st_mode)) { message = "Choose a regular file."; return 0; }
            if (strcmp(name,path) && !confirm("Replace existing file?   Y Yes   N No")) return 0;
        } else if (errno != ENOENT) { message = "Cannot check file."; return 0; }
    }
    if (store_failed() || format_damage()) {
        message = "Read error. Check the original file before saving.";
        return 0;
    }
    if (strcmp(name,path)) {
        if (extension(name,"txt")) text = 1;
        if (extension(name,"doc")) text = 0;
    }
    if (text && !old_form) {
        if (doc.length && !confirm("Plain text loses formatting and links. Save as text?   Y Yes   N No")) return 0;
        doc.text_form = usual_text_form() | TEXT_FROM_WORD;
    } else if (!text) doc.text_form = 0;
    if (!word_save(&doc, name, 1, &message)) {
        doc.text_form = old_form;
        return 0;
    }
    strcpy(path, name);
    if (doc.text_form != old_form) { draft.reached.page = 0; lines_begin(&layout, &doc); invalidate = 1; }
    sync();
    edit_saved(&ed);
    message = "Saved";
    return 1;
}

/* All destructive exits require an explicit answer when the buffer is dirty. */
static int may_leave(void) {
    int k;
    if (!edit_unsaved(&ed)) return 1;
    k = ask("Save changes?   Y Save   N Discard   Esc Cancel");
    message = NULL;
    if (k == 'y' || k == 'Y') return save_file(0);
    return k == 'n' || k == 'N';
}

/* Load into a separate document. A bad path or damaged file must not
   destroy the previous editor, even if the user chose Discard. */
static int load_file(const char *name, int create) {
    Document next;
    struct stat st;
    if (!*name || stat(name, &st)) {
        if (*name && (!create || errno != ENOENT)) { message = "Cannot open file."; return 0; }
        if (!document_new(&next, name)) { message = "Cannot create document."; return 0; }
    } else {
        if (!S_ISREG(st.st_mode)) { message = "Choose a regular file."; return 0; }
        if (!document_open(&next, name, &message)) return 0;
        if (next.text_form && extension(name,"doc")) {
            document_free(&next);
            message = "Not a Word for DOS document. Use .txt for plain text.";
            return 0;
        }
    }
    forget_page();
    if (layout.text.document) editor_free(&ed);
    styles_close();
    editor_begin(&ed, &next);
    strcpy(path, name);
    pos = top = pan = 0;
    goal = -1;
    mark = NONE;
    invalidate = 1;
    lines_begin(&layout, &doc);
    message = read_styles(path,doc.style_sheet,&doc.shown_sheet);
    if (doc.cannot_save) message = doc.cannot_save;
    return 1;
}

/* New starts an untitled Word document. Open only accepts existing files. */
static void change_file(int opening) {
    char name[PATH_CAP];
    *name = 0;
    if (opening && !file_prompt("Open",name,NULL)) return;
    if (may_leave()) load_file(name, 0);
}

/* Named file exports must create a new regular file. */
static const char *check_output(int k, const char *name) {
    struct stat st;
    const char *issue;
    if (k == PDF_EXPORT && !extension(name,"pdf")) return "Use a .pdf filename.";
    if (k == PRINT_FILE && !extension(name,"prn")) return "Use a .prn filename.";
    if ((k == MAKE_INDEX || k == MAKE_TOC) && !extension(name,"doc")) return "Use a .doc filename.";
    issue = output_path(name,NULL);
    if (issue) return issue;
    if (!lstat(name,&st) || errno != ENOENT) return "Choose a new output name.";
    return NULL;
}

/* Preview even unsaved edits. The page engine borrows the console cache. */
static void paper_command(int k) {
    char name[PATH_CAP];
    name[0] = 0;
    if (k == PRINT_DEVICE) {
        const char *dest = getenv("EP_PRINTER"), *mouse = getenv("MOUSE_PORT");
        char question[58];
        struct stat device, input;
        if (!dest || (strcmp(dest,"/dev/lp") && (strncmp(dest,"/dev/ttyS",9) ||
            dest[9] < '0' || dest[9] > '3' || dest[10]))) {
            message = "Set EP_PRINTER to /dev/lp or a free /dev/ttyS0 through ttyS3.";
            return;
        }
        if ((mouse && !strcmp(mouse,dest)) || lstat(dest,&device) || !S_ISCHR(device.st_mode) ||
            fstat(0,&input) || input.st_rdev == device.st_rdev ||
            fstat(1,&input) || input.st_rdev == device.st_rdev) {
            message = "Check the printer port. Do not use the console or mouse port.";
            return;
        }
        strcpy(name,dest);
        strcpy(question,"Print plain text to ");
        strcat(strcat(question,name),"?  Y Yes   N No");
        if (!confirm(question)) return;
    } else if (k != CTRL('P')) {
        if (!file_prompt(k == PRINT_FILE ? "Print to File (.prn)" : "Save as PDF",name,NULL)) return;
        message = check_output(k,name);
        if (message) return;
    }
    message = "Laying out pages...   Esc Cancel export";
    display();
    forget_page();
    message = paper(k,graphics,path,name);
    if (!message && k != CTRL('P')) message = k == PRINT_DEVICE ? "Sent to printer port." : k == PRINT_FILE ? "Print file saved." : "PDF saved.";
    if (!graphics) send_text("\033[0m\033[2J\033[H");
    memset(screen,0,sizeof screen);
    invalidate = 1;
}

/* Compare the document positions as well as the time. A pointer over
   the same screen cell can refer to different words after a scroll. */
static void press_text(void) {
    static struct timeval previous;
    static uint32_t last = NONE;
    struct timeval now;
    if (gettimeofday(&now,NULL) < 0) return;
    if (last == pos && (unsigned long)(now.tv_sec-previous.tv_sec) <= 1 &&
        (unsigned long)((now.tv_sec-previous.tv_sec)*1000000L+now.tv_usec-previous.tv_usec) < 450000UL) {
        last = NONE;
        if (note_around(&ed,pos)) insert_command(OTHER_END);
        else if (pos < doc.length && word_byte(pos)) {
            mark = pos;
            while (mark && word_byte(mark-1) && (!layout.hides_hidden || !omitted(mark-1))) --mark;
            while (pos < doc.length && word_byte(pos) && (!layout.hides_hidden || !omitted(pos))) ++pos;
        }
    } else { last = pos; previous = now; }
}

/* Hit-test against the same line and tab calculations used for the caret. */
static int click(int k) {
    static int selecting, scrolling;
    int x = mouse_x, y = mouse_y;
    if (y == hint_row && wide > BODY && (k == CLICK || (!selecting && !scrolling))) {
        selecting = scrolling = 0;
        if (!x || x == WIDTH-1) return x ? RIGHT : LEFT;
        pos = walk(&current,(x-1)*wide/BODY,0);
        goal = -1;
        edit_cursor_moved(&ed);
        return 0;
    }
    if (k == CLICK) {
        selecting = y >= body_top && y <= last_row;
        scrolling = selecting && view_settings.vertical_scroll && x == WIDTH-1;
        if (scrolling) {
            selecting = 0;
            return y == body_top ? UP : y == last_row ? DOWN :
                   y < thumb ? PRIOR : y >= thumb_end ? NEXT : 0;
        }
    } else if (scrolling) {
        if (y <= body_top+1) return TOP;
        if (y >= last_row-1) return BOTTOM;
        jump_to(line_containing(&layout, doc.length/(last_row-body_top-2)*(y-body_top-1)));
        return 0;
    }
    if (selecting && k == DRAG && (y < body_top || y > last_row)) {
        if (mark == NONE) mark = pos;
        move_to(y < body_top ? UP : DOWN);
    } else if (selecting && y >= body_top && y <= last_row) {
        if (k == CLICK) mark = NONE;
        else if (mark == NONE) mark = pos;
        x = x ? x-1+pan : pan;
        if (paged) pos = page_click(x,y);
        else {
            if (previous[y] == NONE) pos = doc.length;
            else {
                TextLine l = line_from(&layout,previous[y]);
                pos = walk(&l,x,0);
            }
        }
        goal = -1;
        if (k == CLICK) press_text();
        edit_cursor_moved(&ed);
    } else if (k == CLICK) {
        if (!y && (x < 51 || x >= 73)) return MENU;
        if (view_settings.ribbon && y == 1) {
            static const int align[] = {FLUSH_LEFT,CENTER,FLUSH_RIGHT,JUSTIFY};
            if (x >= 44 && x < 49) return OVERTYPE;
            if (doc.text_form) return 0;
            if (x < 42) return x < 23 ? PICK_FONT : PICK_SIZE;
            if (x >= 52 && x < 64) return align[(x-52)/3];
            if (x >= 66 && x < 69) return CTRL('B');
            if (x >= 70 && x < 73) return CTRL('T');
            if (x >= 74 && x < 77) return CTRL('U');
        }
        if (y == last_row+1 && x >= 51 && x < 72) return APPLY_STYLE;
        if (y == last_row+1 && x >= 43 && x < 49) return TOGGLE_LAYOUT;
        if (y == body_top-1 && !show_ruler && x >= 76) return CTRL('Q');
        if (y == body_top-1 && show_ruler && !doc.text_form && x-1+pan > shift) {
            ruler_click = x-1+pan-shift;
            return RULER;
        }
    }
    return 0;
}

/* Keep the quick reference small. The package manual has the full list. */
static void help_box(int about) {
    static const char __far tips[][44] = {
        "F2 Font    F4 Size    Ctrl-G / F5 Go to",
        "Ctrl-N New   Ctrl-O Open   Ctrl-W Save as",
        "Ctrl-P Preview  +/- Zoom  PgUp/PgDn Page",
        "F8 Mark   F9 Page break   Ctrl-L Layout",
        "Ctrl-X Cut   Ctrl-C Copy   Ctrl-V Paste",
        "Ctrl-Z Undo  Ctrl-Y Redo   Ins Overtype",
        "Ctrl-F Find  F3 Next       Ctrl-R Replace",
        "Ctrl-B Bold  Ctrl-T Italic Ctrl-U Underline",
        "Ctrl-K Strikeout   Ctrl-D Double underline",
        "Electric Platen for ELKS  (0.6.4 base)",
        "Original author: ZeroBaud",
        "Word for DOS documents and plain text",
        "GNU GPL v3 or later     No warranty",
        "See man epwrite for keys and file limits."
    };
    int i, y = 5;
    dialog_title(y++,about ? "About Electric Platen" : "Keys");
    for (i=about ? 9 : 0; i<(about ? 14 : 9); ++i) {
        int x;
        char text[sizeof tips[0]];
        for (x=0; x<sizeof text-1 && tips[i][x]; ++x) text[x] = tips[i][x];
        text[x] = 0;
        overlay(y++,text,NULL,0);
    }
    dialog_end(y,"Press a key to return");
    mouse_key();
}

/* Follow Draft's own row count. A checkpoint on the requested page
   might already be halfway down it, so start strictly before it. */
static uint32_t draft_destination(unsigned wanted) {
    PagePoint p = {0,1,0};
    unsigned i;
    while (!draft.total && draft.reached.page <= wanted) {
        if (stop_count()) return NONE;
        count_draft(8);
    }
    if (draft.total && wanted > draft.total) {
        wanted = draft.total;
        message = "Number too large. Went to the last page.";
    }
    for (i=0; i<32; ++i)
        if (points[i].page < wanted && points[i].place > p.place) p = points[i];
    for (;;) {
        TextLine line = line_from(&draft.breaker,p.place);
        int part;
        if (!(i++ % 16) && stop_count()) return NONE;
        for (part = -rows_above(&line); part <= rows_below(&line); ++part) {
            pages_enter_row(&draft,&line,part,&p);
            if (!part && p.page >= wanted) {
                here = p;
                return line.start;
            }
            pages_leave_row(&draft,&line,part,&p);
        }
        if (line.final || line.next <= p.place) return line.start;
        p.place = line.next;
    }
}

/* Match printed numbers across section restarts. The cache may evict
   the visible sheet during this search, even when Esc cancels it. */
static uint32_t layout_destination(unsigned wanted) {
    unsigned index = 0, largest = 0;
    uint32_t last = NONE;
    invalidate = 1;
    while (index < 65535 && !stop_count()) {
        const Sheet *sheet;
        size_t i;
        index = sheets_skip_to(pages,index,wanted,&largest);
        sheet = sheet_get_stoppable(pages,index++,stop_count);
        if (!sheet) break;
        for (i=0; i<sheet->count; ++i) {
            const SheetPiece *p = sheet->pieces+i;
            if ((p->flags & (PIECE_HAS_TEXT|PIECE_IS_COPY|PIECE_IS_SOURCE)) != PIECE_HAS_TEXT) continue;
            if (sheet->number == wanted) return p->start;
            if (sheet->number > largest) largest = sheet->number;
            last = p->start;
            break;
        }
    }
    if (sheets_failed(pages) || wanted <= largest) return NONE;
    message = "Number too large. Went to the last page.";
    return last;
}

/* Both note kinds share a counter, restarted at each section. Look
   beyond the cursor first and wrap if this number occurs only earlier. */
static uint32_t link_destination(int kind, unsigned wanted) {
    uint32_t first = NONE, last = NONE;
    unsigned n = 1, largest = 0;
    size_t i;
    if (kind == 's') {
        if (wanted == 1) return 0;
        last = 0;
        largest = 1;
    }
    for (i=0; i<doc.link_count; ++i) {
        const Link *link = doc.links+i;
        if (!(i%128) && stop_count()) return NONE;
        if (link->kind == SECTION_END) {
            if (kind != 's') { n = 1; continue; }
            ++n;
        } else {
            if (kind == 's' || link->kind != NOTE_NUMBER) continue;
            if (text_byte(&layout.text,link->place) != (kind == 'f' ? 5 : 4)) {
                ++n;
                continue;
            }
        }
        last = link->place;
        if (n == wanted) {
            if (last > pos) return last;
            if (first == NONE) first = last;
        }
        if (largest < n) largest = n;
        if (kind != 's') ++n;
    }
    if (first != NONE || wanted <= largest) return first;
    message = "Number too large. Went to the last one.";
    return last;
}

/* Plain numbers refer to the active view. P retains the paragraph shortcut. */
static void go_page(void) {
    char text[12] = "", *s = text;
    int kind = 0;
    unsigned long wanted = 0;
    uint32_t place;
    if (!prompt("Page, S section, F note, A comment, P paragraph",text,sizeof text)) return;
    if (*s && (*s < '0' || *s > '9')) kind = *s++ | 32;
    if (kind == 'p') { go_to_text(s,0); return; }
    while (*s >= '0' && *s <= '9') {
        unsigned d = *s++-'0';
        if (wanted > 429496729UL || (wanted == 429496729UL && d > 5)) { wanted = 0; break; }
        wanted = wanted*10+d;
    }
    if (*s || !wanted || (kind && kind != 'f' && kind != 'a' && kind != 's')) {
        message = "Use a positive number, for example 3, S2, F1 or A4.";
        return;
    }
    if (wanted > 65535UL) wanted = 65535UL;
    interrupted = 0;
    place = kind ? link_destination(kind,(unsigned)wanted) :
            paged ? layout_destination((unsigned)wanted) : draft_destination((unsigned)wanted);
    if (interrupted) message = "Stopped. The cursor stayed in place.";
    else if (place == NONE) message = "That number was not found.";
    else {
        jump_to(place);
        if (!kind) {
            pan = 0;
            if (!paged) top = place;
            else first_row = 0;
        }
    }
}

/* Browse the high half of the current DOC code page on any keyboard. */
static int pick_letter(void) {
    static int last = 130;
    int n = last, digits = 0;
    invalidate = 1;
    for (;;) {
        int i, j, k;
        char caption[14];
        strcpy(caption,doc.code_page == 850 ? "CP850   " : "CP437   ");
        decimal(caption+8,digits ? digits : n);
        dialog_title(4,caption);
        for (i=0; i<8; ++i) {
            panel(i+5);
            decimal(caption,128+i*16);
            label(17,caption,BAR);
            for (j=0; j<16; ++j) {
                int code = 128+i*16+j;
                row[23+2*j] = code;
                if (code == n) ink[23+2*j] = CHOSEN;
            }
            paint(i+5);
        }
        dialog_end(13,"Arrows or number    Enter  Insert    Esc  Cancel");
        k = key();
        if (k == 27 || k < 0) return 0;
        if (k == 10 || k == 13) {
            if (digits && (digits < 128 || digits > 255)) { digits = 0; continue; }
            return last = n;
        }
        if (k >= '0' && k <= '9') {
            digits = (digits % 100)*10 + k-'0';
            if (digits >= 128 && digits <= 255) n = digits;
        } else {
            digits = 0;
            if (k == LEFT) --n;
            if (k == RIGHT) ++n;
            if (k == UP) n -= 16;
            if (k == DOWN) n += 16;
            n = (n & 127) + 128;
        }
    }
}

/* Route keyboard commands to the original editing engine. */
static void run(void) {
    int marking = 0;
    hint_row = last_row+2;
    local_pc = pc_console();
    load_view(local_pc && !graphics);
    typewriter = !view_settings.printed_breaks;
    paged = view_settings.layout;
    lines_hidden_progress = progress;
    lines_begin(&layout, &doc);
    lines_remember(&layout);
    if (graphics == CGA) {
        /* BIOS mode 6 has just cleared every scanline. */
        memset(screen,' ',sizeof screen);
        memset(colors,NORMAL,sizeof colors);
    }
    while (!stopped) {
        uint32_t a, b;
        int k, result = EDIT_NOTHING, keep = 0;
        /* Preserve the exact end of a Find selection before hidden text. */
        if (layout.hides_hidden && mark == NONE) pos = visible(pos,0);
        a = begin();
        b = finish();
        display();
        if (lines_hidden_cancelled) {
            lines_hidden_cancelled = 0;
            view_settings.hidden_text = 1;
            forget_page();
            lines_begin(&layout,&doc);
            top = line_containing(&layout,pos);
            invalidate = 1;
            message = "Stopped. Showing hidden text.";
            continue;
        }
        if (graphics) cga_cursor(1+cx-pan, cy);
        while (!paged && !draft.is_settled && (!draft.total || !here.page) && !pending()) {
            unsigned before = here.page;
            count_draft(4);
            if (draft.is_settled || here.page != before) {
                status();
                if (!graphics) at(cy,1+cx-pan);
                flush();
            }
        }
        k = mouse_key();
        if (graphics) cga_cursor(1+cx-pan, cy);
        message = NULL;
        if (k == CLICK || k == DRAG) {
            marking = 0;
            k = click(k);
            if (!k) continue;
            if (k == MENU) { k = menu(heading()); display(); }
        } else if (k == MENU || k == 27) {
            if (k == 27 && mark != NONE) { mark = NONE; marking = 0; continue; }
            k = menu(0);
            display();
        }
        if (k < 0) break;
        if (k == HELP || k == ABOUT) { help_box(k == ABOUT); continue; }
        if ((k >= UP && k <= END) || k == PRIOR || k == NEXT || k == TOP || k == BOTTOM ||
            (k >= PREV_WORD && k <= NEXT_PARA)) {
            /* Only F8 latches the selection across unshifted movement.
               A search match or Select All must not swallow the next edit. */
            if (shifted && mark == NONE) mark = pos;
            if (!shifted && !marking) mark = NONE;
            move_to(k);
            if (!marking && pos == mark) mark = NONE;
            continue;
        }
        marking = 0;
        goal = -1;
        switch (k) {
        case 0: continue;
        case CTRL('Q'): if (may_leave()) return; continue;
        case CTRL('N'): case CTRL('O'): change_file(k == CTRL('O')); continue;
        case MARK_ENTRY: case HEADING: result = mark_entry(k); invalidate = 1; break;
        case CTRL('L'): case TOGGLE_LAYOUT:
            forget_page();
            paged = !paged;
            pan = 0;
            top = lines_back(&layout,line_containing(&layout,pos),4);
            continue;
        case MAKE_INDEX: case MAKE_TOC: forget_page(); result = generate_list(k); invalidate = 1; break;
        case CTRL('P'): case PDF_EXPORT: case PRINT_FILE: case PRINT_DEVICE: paper_command(k); continue;
        case CTRL('S'): case CTRL('W'): save_file(k == CTRL('W')); continue;
        case OVERTYPE: overtype = !overtype; edit_cursor_moved(&ed); continue;
        case RIBBON_SWITCH: case STATUS_SWITCH:
            if (k == RIBBON_SWITCH) view_settings.ribbon ^= 1;
            else view_settings.status_bar ^= 1;
            invalidate = 1;
            continue;
        case SHOW_RULER: show_ruler = !show_ruler; continue;
        case PRINTER_SETUP:
        case BREAKS: case SHOW_ALL: case SEARCH_OPTIONS: case VIEW_OPTIONS:
            if (k == BREAKS) {
                if (tty_fonts) message = "TTY uses fixed widths.";
                else view_settings.printed_breaks = !view_settings.printed_breaks;
            } else if (k == SHOW_ALL) {
                int all = view_settings.spaces && view_settings.tabs &&
                          view_settings.paragraph_marks && view_settings.hidden_text;
                view_settings.spaces = view_settings.tabs =
                    view_settings.paragraph_marks = view_settings.hidden_text = !all;
            } else options(k);
            if (k == VIEW_OPTIONS) memset(screen,0,sizeof screen);
            if (typewriter == view_settings.printed_breaks || layout.hides_hidden == view_settings.hidden_text) {
                typewriter = !view_settings.printed_breaks;
                forget_page();
                lines_begin(&layout,&doc);
                top = line_containing(&layout,pos);
            }
            invalidate = 1;
            continue;
        case CTRL('F'): case FIND_PREVIOUS: case FIND_NEXT: case CTRL('R'): case REPLACE_ALL:
            result = search_command(k); break;
        case CTRL('G'): case GO_PAGE: go_page(); continue;
        case GO_PARA: case GO_LINE: go_to(k == GO_LINE); continue;
        case MANUAL: manual(); continue;
        case WORD_COUNT: word_count(); continue;
        case ATTACH: case APPLY_STYLE: case DETACH: case DEFINE_STYLE: case RECORD_STYLE:
            result = sheet_command(k,path);
            keep = 1;
            break;
        case PICTURE:
            result = add_picture(path);
            invalidate = 1;
            break;
        case BOOKMARK: case REMOVE_MARK: case GOTO_MARK: case OTHER_END:
        case FOOTNOTE: case ANNOTATION: case FILE_INSERT:
            result = insert_command(k);
            keep = k == BOOKMARK || k == REMOVE_MARK;
            invalidate = 1;
            break;
        case PAGE: case CHOOSE_BREAK: {
            int which;
            if (doc.text_form) { message = "Breaks need a Word for DOS .doc file."; continue; }
            which = k == PAGE ? BREAK_PAGE : choose_action(k);
            if (which < 0) continue;
            result = insert_break(&ed,&pos,a,b,which);
            break;
        }
        case RULER: case FONT: case PARAGRAPH: case TABS: case BORDER: case HEADER: case FRAME:
        case MARGINS: case COLUMNS: case PAGE_NUMBERS:
            result = settings(k,NULL);
            keep = 1;
            break;
        case MARK_TEXT:
            marking = mark == NONE;
            mark = marking ? pos : NONE;
            continue;
        case CTRL('A'): edit_select_all(&ed, pos, &mark, &pos); edit_cursor_moved(&ed); continue;
        case CTRL('Z'): result = edit_undo(&ed,&pos); break;
        case CTRL('Y'): result = edit_redo(&ed,&pos); break;
        case CTRL('C'): case CTRL('X'):
            if (a == b) { message = "Press F8 and move to select text first."; continue; }
            result = k == 3 ? edit_copy(&ed,a,b) : edit_cut(&ed,&pos,a,b);
            break;
        case CTRL('V'): result = edit_paste(&ed,&pos,a,b); break;
        case CTRL('B'): case CTRL('T'): case CTRL('U'): case CTRL('K'): case CTRL('D'):
        case PICK_FONT: case PICK_SIZE:
        case CENTER: case FLUSH_LEFT: case FLUSH_RIGHT: case JUSTIFY:
            result = style(k,a,b); keep = 1; break;
        case 8: case 127: case DEL:
            result = a != b ? edit_erase(&ed,&pos,a,b) :
                k == DEL ? edit_delete(&ed,&pos) : edit_backspace(&ed,&pos);
            break;
        case BAD_LETTER: message = "Character unavailable in this code page."; continue;
        case CTRL('E'):
            k = pick_letter();
            if (!k) continue;
            goto type_letter;
        case 13: case 10: result = edit_enter_over(&ed,&pos,a,b); break;
        default:
            if (k != 9 && (k < 32 || k == 127 || k > 255)) continue;
        type_letter:
            if (overtype && a == b && b < doc.length && text_byte(&layout.text,b) >= 32) ++b;
            result = edit_letter_over(&ed,&pos,a,b,letter_from_byte(k,doc.code_page));
            /* Drain a burst of printable input before recalculating the screen.
             * Special keys must still see the new cursor and line breaks. */
            while (!overtype && result == EDIT_DONE && next_byte < received &&
                   input_bytes[next_byte] >= 32 && input_bytes[next_byte] < 127)
                result = edit_letter(&ed,&pos,input_bytes[next_byte++]);
        }
        if (result < 0 && !message) {
            switch (result) {
            case EDIT_NO_ROOM: message = "No room. Check memory and disk space."; break;
            case PROBLEM_NO_WIDTH: case PROBLEM_NO_HEIGHT: case PROBLEM_COLUMNS_NO_ROOM:
                message = "Margins or columns leave no room for text."; break;
            case EDIT_STYLED: case PROBLEM_SECTION_STYLED: message = "This change needs a style sheet."; break;
            case PROBLEM_NO_PAGES: message = "Choose at least one page for the header or footer."; break;
            case PROBLEM_LAST_EMPTY: message = "Enter the header or footer text first."; break;
            case PROBLEM_RANGE: message = "Value out of range."; break;
            default: message = "Cannot change this text.";
            }
        }
        if (result != EDIT_NOTHING) {
            if (!keep) mark = NONE;
            if (keep || k == REPLACE_ALL) invalidate = 1;
            lines_begin(&layout, &doc);
            if (layout.hides_hidden && k >= 32 && k < 127 && pos && omitted(pos-1))
                message = "Typing hidden text. See View, Preferences.";
            if (top) top = line_containing(&layout, top > pos ? pos : top);
        }
    }
}

/* Main and batch commands share opening, style resolution and cleanup. */
int main(int argc, char **argv) {
    struct termios raw;
    const char *name, *destination = NULL;
    const char *problem = NULL, *notice = NULL;
    int job = 0, ok = 0;
    int request = argc > 1 ? display_option(argv[1]) : -1;
    if (argc > 1 && !strcmp(argv[1],"-g")) request = CGA;
    if (request >= 0) {
        ++argv;
        --argc;
    }
    if (argc >= 2 && (!strcmp(argv[1],"-p") || !strcmp(argv[1],"-i") || !strcmp(argv[1],"-t"))) {
        job = argv[1][1] == 'i' ? MAKE_INDEX : argv[1][1] == 't' ? MAKE_TOC : CTRL('P');
        ++argv;
        --argc;
        if (argc == 3) {
            destination = argv[2];
            if (job == CTRL('P')) job = extension(destination,"prn") ? PRINT_FILE : PDF_EXPORT;
        }
    }
    name = argc > 1 ? argv[1] : "";
    if (argc > (job ? 3 : 2) || *name == '-' || strlen(name) >= PATH_CAP ||
        (job && !*name) || (job && job != CTRL('P') && !destination) ||
        (destination && (request >= 0 || strlen(destination) >= PATH_CAP)))
        problem = "Usage: epwrite [-text|-cga|-g|-ega|-vga|-hwvga] [[-p] file]\r\n  epwrite -p file new.pdf|new.prn\r\n  epwrite -i|-t file.doc new.doc";
    else if (!destination && (tcgetattr(0,&saved) || !isatty(1))) problem = "Requires an 80x25 console.";
    else if (!store_open(4) || !formats_open()) problem = "Not enough memory.";
    else if (!(ok = load_file(name,!job))) problem = message;
    if (ok && destination) {
        signal(SIGHUP,stop); signal(SIGTERM,stop); signal(SIGINT,stop);
        if (message) { send_text(message); send_text("\r\n"); flush(); }
        problem = check_output(job,destination);
        if (!problem) {
            if (job == MAKE_INDEX || job == MAKE_TOC) {
                if (generate_list(job) != EDIT_DONE) problem = message ? message : "Cannot generate list.";
                else if (word_save(&doc,destination,0,&problem)) notice = "Document copy saved.";
            } else {
                problem = paper(job,0,path,(char *)destination);
                notice = job == PRINT_FILE ? "Print file saved." : "PDF saved.";
            }
        }
    } else if (ok) {
        raw = saved;
        raw.c_lflag &= ~(ECHO | ICANON | ISIG | IEXTEN);
        raw.c_iflag &= ~(IXON | IXOFF | ICRNL | INLCR | IGNCR);
        raw.c_oflag &= ~OPOST;
        raw.c_cc[VMIN] = 1;
        raw.c_cc[VTIME] = 0;
        signal(SIGHUP,stop); signal(SIGTERM,stop); signal(SIGINT,stop);
        if (!tcsetattr(0,TCSANOW,&raw)) {
            graphics = request < 0 ? display_default(getenv("MODE")) : request;
            if (graphics && display_open(graphics)) {
                graphics = TEXT;
                if (request > 0) problem = "Graphics need a matching adapter and free tty1 in 80-column color mode.";
            }
            if (!problem) {
                if (graphics == CGA) last_row = CGA_LAST;
                else if (graphics) planar_pitch = graphics == EGA ? 14 : 19;
                if (!graphics && job) send_text("\033[0m\033[2J");
                if (job) problem = paper(job,graphics,path,NULL);
                else {
                    interactive = 1;
                    mouse_start(last_row+3);
                    run();
                    mouse_end();
                }
                if (graphics) display_close();
                send_text("\033[0m\033[2J\033[H"); flush();
            }
            tcsetattr(0,TCSANOW,&saved);
        } else problem = "Cannot set terminal mode.";
    }
    if (ok) {
        forget_page();
        clipping_free();
        editor_free(&ed);
    }
    styles_close();
    formats_close();
    store_close();
    if (problem || notice) { send_text(problem ? problem : notice); send_text("\r\n"); flush(); }
    return problem || stopped;
}
