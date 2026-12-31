/* Electric Platen for an 80 by 25 ELKS console. One document per process.
 * Positions are original document byte offsets, including both bytes of CR LF. */
#include "screen_cga.h"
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
static int last_row = 22, thumb, thumb_end, wide;
static int graphics, overtype;
int interactive, local_pc;
Editor ed;
#define doc (ed.document)
ViewSettings view_settings;
LineBreaker layout;
static TextLine current;
static uint32_t previous[ROWS];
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
static unsigned char __far colors[ROWS][WIDTH];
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

/* Cached cells hold one byte in the document's code page. */
static void emit_cell(unsigned char byte) {
    if (byte < 128) emit(byte);
    else {
        uint32_t ch = letter_from_byte(byte,doc.code_page);
        if (local_pc) {
            int pc = byte_from_letter(ch,437);
            emit(pc < 0 || pc == 255 ? (ch == 160 ? ' ' : '?') : pc);
        } else {
            char utf[4];
            int i, n = put_letter(utf,ch);
            for (i=0; i<n; ++i) emit(utf[i]);
        }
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

/* The screen cache is in a separate 8086 data segment. */
static void saved_row(int y) {
    int x;
    fmemcpy(row,screen[y],WIDTH);
    for (x=0; x<WIDTH; ++x) ink[x] = colors[y][x];
}

/* On real CGA, the important case is one new letter on one line. */
static void paint(int y) {
    int x = 0, end = WIDTH, last = -1;
    if (y >= FIRST && y <= last_row) {
        row[WIDTH-1] = y == FIRST ? '^' : y == last_row ? 'v' : ' ';
        ink[WIDTH-1] = y == FIRST || y == last_row || (y >= thumb && y < thumb_end) ? TITLE : TRACK;
    }
    while (x < end && screen[y][x] == row[x] && colors[y][x] == ink[x]) ++x;
    if (x == end) return;
    while (screen[y][end-1] == row[end-1] && colors[y][end-1] == ink[end-1]) --end;
    if (graphics) {
        /* The 80th column is outside the ANSI cache but inside the CGA page. */
        cga_draw(WIDTH,y,' ',y == 0 || y == last_row+1 ? BAR : NORMAL);
        for (; x < end; ++x) {
            if (screen[y][x] == row[x] && colors[y][x] == ink[x]) continue;
            screen[y][x] = row[x];
            colors[y][x] = ink[x];
            cga_draw(x, y, row[x] < 128 ? row[x] : (unsigned)letter_from_byte(row[x],doc.code_page), ink[x]);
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

/* Keep the caret on screen. Recalculate wrapping from the paragraph when
 * moving back or editing at the top of a scrolled page. */
static int locate(int changed, uint32_t from) {
    int y, first = FIRST;
    if (top > pos) top = lines_back(&layout, line_containing(&layout, pos), 4);
    /* Reuse row starts above the first affected paragraph. After a
       cursor move alone the entire break table is still valid. */
    if (!invalidate && previous[FIRST] == top) {
        for (y=last_row; y>FIRST; --y) {
            uint32_t p = previous[y];
            if (p <= pos && (!changed || (p < from && starts_paragraph(&layout.text,p)))) {
                first = y;
                break;
            }
        }
    }
    for (;;) {
        uint32_t p = first == FIRST ? top : previous[first];
        for (y = first; y <= last_row; ++y) {
            current = line_from(&layout, p);
            if (current.final || pos < current.next || current.next <= p) {
                cy = y;
                walk(&current, -1, 0);
                if (cx < pan || cx >= pan+BODY) pan = cx < BODY ? 0 : cx-BODY+6;
                return first;
            }
            p = current.next;
        }
        {
            uint32_t here = line_containing(&layout, pos);
            uint32_t above = lines_back(&layout, here, last_row-FIRST-3);
            first = FIRST;
            top = above > top ? above : p;
        }
    }
}

/* Keep a single sheet in working memory. The page engine keeps sparse
   starting points for the rest. Release it before a print or file change. */
static void forget_page(void) {
    sheets_free(pages);
    pages = NULL;
    draft.reached.page = 0;
    page = NULL;
    caret = NULL;
    shift = first_row = 0;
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
    if (caret->row > first_row+last_row-FIRST) first_row = caret->row-last_row+FIRST;
    cy = FIRST+caret->row-first_row;
    return 1;
}

/* Draw only the requested part of a rule, even on a wide sheet. */
static void rule_cells(int left, int width, int ch) {
    int end = left+width;
    if (left < 1) left = 1;
    if (end > WIDTH) end = WIDTH;
    if (left < end) {
        memset(row+left,ch,end-left);
        memset(ink+left,GUIDE,end-left);
    }
}

/* Columns and floating frames share a terminal row. Build it from the
   sheet's pieces before updating the screen. Never retain rendered pages. */
static void page_row(int y) {
    size_t i;
    int r = y-FIRST+first_row, left = 1+inset-pan;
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
            if (piece == caret) rule_cells(x,piece->width,'=');
        } else {
            const ParagraphShape *shape = paragraph_shape(&layout,l.format);
            if (shape->border_sides & SIDE_LEFT) rule_cells(x+shape->border_left-1,1,'|');
            if (shape->border_sides & SIDE_RIGHT) rule_cells(x+piece->width-shape->border_right,1,'|');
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
    int count = k == UP || k == DOWN ? 1 : last_row-FIRST;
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
        if (!(piece->flags & PIECE_HAS_TEXT) || piece->row != first_row+y-FIRST) continue;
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
    paint(2);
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
        if (mouse_y != 2) {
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
        paint(2);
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
    label(20,"| Line",BAR);
    known(text,paged ? caret->row : here.page ? here.used+1 : 0);
    label(27,text,BAR);
    label(33,"Col",BAR);
    decimal(text,cx-shift+1);
    label(37,text,BAR);
    label(43,paged ? "Layout" : "Draft",BAR);
    label(51,"Style",BAR);
    if (code < NORMAL_STYLE || code >= NORMAL_SECTION_STYLE) code = NORMAL_STYLE;
    style_name(code,text);
    if (!*text) decimal(text,code);
    text[13] = 0;
    label(57,"              v",BUTTON);
    label(58,text,BUTTON);
    label(75,ega ? "EGA" : graphics ? "CGA" : "TTY",BAR);
    paint(last_row+1);
    blank(TITLE);
    wide = paged ? page->section.whole+2*SHEET_EDGE : current.page_width;
    if (message) wide = 0;
    if (wide > BODY) {
        int x;
        row[0] = '<';
        row[WIDTH-1] = '>';
        for (x=1; x<=BODY; ++x) {
            int col = (x-1)*wide/BODY;
            if (col < pan || col >= pan+BODY) ink[x] = TRACK;
        }
    } else label(1,message ? message : paged ?
        "Esc  Menus    F2  Draft    Ctrl+S  Save    Ctrl+F  Search" :
        "Esc  Menus    F1  Keys    Ctrl+S  Save    Ctrl+F  Search",TITLE);
    paint(last_row+2);
}

/* The ampersand marks the keyboard shortcut. A dash separates groups. */
typedef struct { char name[26]; int action; } Item;
static const Item __far file_items[] = {
    {"&New               Ctrl+N",14},{"&Open...           Ctrl+O",15},
    {"&Save              Ctrl+S",19},{"Save &As...        Ctrl+W",23},
    {"Save as P&DF...",PDF_EXPORT},{"-",0},{"&Print to File...",PRINT_FILE},
    {"Print Pre&view     Ctrl+P",16},{"-",0},{"E&xit              Ctrl+Q",17},{"",0}
};
static const Item __far edit_items[] = {
    {"&Undo              Ctrl+Z",26},{"Re&do              Ctrl+Y",25},{"-",0},
    {"Cu&t               Ctrl+X",24},{"&Copy              Ctrl+C",3},{"&Paste             Ctrl+V",22},
    {"Select &All        Ctrl+A",1},{"&Mark              Ctrl+K",11},{"-",0},
    {"&Search...         Ctrl+F",6},{"Find &Next             F3",FIND_NEXT},
    {"Find Pre&vious",FIND_PREVIOUS},{"&Replace...        Ctrl+R",18},
    {"Replace A&ll...",REPLACE_ALL},{"Search &Options...",SEARCH_OPTIONS},
    {"&Go To...              F5",GO_PAGE},{"Go to &Bookmark...",GOTO_MARK},{"",0}
};
static const Item __far view_items[] = {
    {"&Layout / Draft        F2",TOGGLE_LAYOUT},{"&Printed Line Breaks",BREAKS},
    {"&Ruler",SHOW_RULER},{"Show &Marks            F7",SHOW_ALL},
    {"Pr&eferences...",VIEW_OPTIONS},{"",0}
};
static const Item __far insert_items[] = {
    {"Page &Break        Ctrl+L",PAGE},{"Co&lumn Break",COLUMN},{"&Section Break...",SECTION},
    {"Foot&note",FOOTNOTE},{"&File...",FILE_INSERT},{"Book&mark...",BOOKMARK},
    {"&Delete Bookmark...",REMOVE_MARK},{"Page N&umbers...",PAGE_NUMBERS},{"-",0},
    {"&Annotation...",ANNOTATION},{"&Picture...",PICTURE},{"C&haracter...      Ctrl+E",5},{"-",0},
    {"Inde&x Entry...",MARK_ENTRY},{"&Index...",MAKE_INDEX},{"H&eading...",HEADING},
    {"Table of &Contents...",MAKE_TOC},{"",0}
};
static const Item __far format_items[] = {
    {"&Character...          F4",FONT},{"&Font",PICK_FONT},{"&Size",PICK_SIZE},
    {"&Bold              Ctrl+B",2},
    {"&Italic            Ctrl+T",20},{"&Underline         Ctrl+U",21},
    {"&Paragraph...",PARAGRAPH},{"&Tabs...",TABS},{"Tabs on &Ruler         F6",RULER},
    {"B&orders...",BORDER},{"S&ection / Columns...",COLUMNS},
    {"&Margins...",MARGINS},{"&Header/Footer...",HEADER},{"Positio&n...",FRAME},
    {"&Define Styles...",DEFINE_STYLE},{"App&ly Style...",APPLY_STYLE},
    {"&Attach Style Sheet...",ATTACH},{"Detach Sheet (&X)",DETACH},{"",0}
};
static const Item __far utilities_items[] = {
    {"&Word Count",WORD_COUNT},{"Overt&ype             Ins",OVERTYPE},{"-",0},
    {"Go to &Paragraph   Ctrl+G",7},{"Go to &Line...",GO_LINE},{"&Note Link",OTHER_END},
    {"&Top",TOP},{"&Bottom",BOTTOM},{"Previous W&ord",PREV_WORD},{"Next Wor&d",NEXT_WORD},
    {"Previous Pa&ragraph",PREV_PARA},{"Ne&xt Paragraph",NEXT_PARA},{"-",0},
    {"Align Le&ft",FLUSH_LEFT},{"&Center",CENTER},{"Align R&ight",FLUSH_RIGHT},
    {"&Justify",JUSTIFY},{"",0}
};
static const Item __far help_items[] = {{"&Keys...               F1",HELP},{"&About...",ABOUT},{"",0}};
static const Item __far *const commands[] = {
    file_items,edit_items,view_items,insert_items,format_items,utilities_items,help_items
};
enum { MENUS = sizeof commands / sizeof *commands };
static const unsigned char columns[] = {2,9,16,23,32,41,74};

/* Estimate visible bytes from the row starts. The same bounded scale
   works for tall Layout sheets without paginating the rest of the file. */
static void scroll_bar(void) {
    int track = last_row-FIRST-1, y, length;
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
    thumb = FIRST+1;
    if (size > visible) {
        if (first > size-visible) first = size-visible;
        thumb += (int)(first*(track-length)/(size-visible));
    }
    thumb_end = thumb+length;
    for (y=FIRST+1; y<last_row; ++y)
        if (colors[y][WIDTH-1] != (y >= thumb && y < thumb_end ? TITLE : TRACK)) {
            saved_row(y);
            paint(y);
        }
}

/* Draw only the visible draft. No full-document or per-paragraph allocation. */
void display(void) {
    int y, values[LETTER_PROPERTIES];
    static uint32_t old_size;
    static int old_pan, selected, painted, old_first;
    static unsigned old_page;
    int refresh;
    uint32_t p, from = 0, behind = 0;
    int changed = edit_changes(&ed, &from, &behind);
    int first = FIRST;
    if (!paged || !page_locate(changed,from,behind)) first = locate(changed,from);
    if (!paged) draft_position(changed);
    if (old_pan != pan || selected || mark != NONE) invalidate = 1;
    refresh = invalidate || changed || (paged && (old_page != page->index || old_first != first_row));
    if (painted && refresh) {
        fmemset(screen,0,sizeof screen);
        painted = 0;
        invalidate = 1;
    }
    edit_letter_values(&ed, pos, pos, values);
    blank(BAR);
    label(2,"File   Edit   View   Insert   Format   Utilities",BAR);
    label(74,"Help",BAR);
    for (y=0; y<MENUS; ++y) ink[columns[y]] = HOT;
    paint(0);
    blank(RIBBON);
    if (!doc.text_form) {
        char size[16];
        int font = values[FONT_NUMBER], align = paragraph_shape(&layout,current.format)->alignment;
        label(2,"Font",RIBBON);
        label(8,"             v",BUTTON);
        label(9,font < 8 ? "Courier" : font < 16 ? "Helvetica" : "Times",BUTTON);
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
        paint(2);
    }
    /* When a paragraph stops moving, later rows still have the same contents.
     * Never reuse an old row across a selection change, pan or open menu. */
    if (invalidate) first = FIRST;
    p = first == FIRST ? top : previous[first];
    for (y = first; y <= last_row; ++y) {
        uint32_t old = previous[y];
        if (paged) { page_row(y); continue; }
        previous[y] = p;
        if (!invalidate) {
            if (p == NONE && old == NONE) continue;
            if (p != NONE && old != NONE) {
                if (!changed && p == old) break;
                if (changed && p > doc.length-behind && old_size-old == doc.length-p &&
                    starts_paragraph(&layout.text,p)) {
                    for (++y; y <= last_row && previous[y] != NONE; ++y)
                        previous[y] = doc.length - (old_size-previous[y]);
                    break;
                }
            }
        }
        blank(NORMAL);
        if (p != NONE) {
            TextLine l = line_from(&layout, p);
            if (l.has_column_break && l.start == l.end) label(2,"--- Column break ---",GUIDE);
            else if (l.break_kind)
                label(2, l.break_kind == PAGE_BREAK ? "--- Page break ---" : "--- Section break ---", GUIDE);
            else walk(&l, 0, 1);
            p = l.final || l.next <= p ? NONE : l.next;
        }
        paint(y);
    }
    scroll_bar();
    if (paged && graphics && refresh) {
        painted = layout_pictures(pages,page,first_row,1+inset-pan,path);
        old_page = page->index;
        old_first = first_row;
    }
    old_pan = pan;
    selected = mark != NONE;
    old_size = doc.length;
    invalidate = 0;
    status();
    if (!graphics) at(cy, 1+cx-pan);
    flush();
}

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
        int count = k == UP || k == DOWN ? 1 : last_row-FIRST;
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
    paint(last_row+1);
    flush();
    return key();
}

/* Draw one row of a centred dialog over the existing document. */
void overlay(int y, const char *left, const char *right, int chosen) {
    int attr = chosen ? CHOSEN : BAR;
    saved_row(y);
    memset(row+14, ' ', 51);
    memset(ink+14, attr, 51);
    label(16, left, attr);
    if (right) {
        memset(ink+42,chosen ? BUTTON : RIBBON,21);
        label(42,right,chosen ? BUTTON : RIBBON);
    }
    row[14] = row[64] = '|';
    ink[14] = ink[64] = BAR;
    paint(y);
    flush();
    invalidate = 1;
}

/* A small scrolling input field in all displays. Typing replaces the
   suggested value. Arrow keys start editing it instead. */
int field_input(int y, int left, int width, char *text, int capacity, int form) {
    int n = strlen(text), at_char = n, fresh = n != 0 && form != 3, first = 0;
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
        memset(ink+left, fresh ? CHOSEN : TITLE, width);
        paint(y);
        x = left + at_char - first;
        if (graphics) cga_cursor(x, y);
        else at(y, x);
        flush();
        k = mouse_key();
        if (graphics) cga_cursor(x, y);
        if (k == CLICK) {
            if (form != 1 && form != 4) {
                if (mouse_y == 12 && mouse_x >= 29 && mouse_x < 58) return mouse_x < 41;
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

/* A single-field prompt occupies the status line. */
int entry(const char *caption, char *text, unsigned capacity, int form) {
    overlay(8,caption,NULL,1);
    overlay(9,"",NULL,0);
    overlay(10,"",NULL,0);
    overlay(11,"",NULL,0);
    overlay(12,"             [ Enter OK ]  [ Esc Cancel ]",NULL,1);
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

/* Restore the document between adjacent menus. Use the status hint line
   for navigation so even the longest menu fits the CGA screen. */
static int menu(int m) {
    int i = 0;
    for (;;) {
        int j, n = 0, c, col = columns[m]-1, x;
        const Item __far *items = commands[m];
        if (col > WIDTH-28) col = WIDTH-28;
        saved_row(0);
        for (x=columns[m]; x<WIDTH && row[x]!=' '; ++x) ink[x] = CHOSEN;
        paint(0);
        while (items[n].name[0]) ++n;
        for (j = 0; j < n; ++j) {
            int attr = j == i ? CHOSEN : BAR;
            const char __far *name = items[j].name;
            saved_row(j+1);
            memset(row+col,items[j].action ? ' ' : '-',28);
            memset(ink+col,attr,28);
            row[col] = row[col+27] = '|';
            for (x=col+2; *name; ++x) {
                if (*name == '&') {
                    if (j != i) ink[x] = HOT;
                    ++name;
                }
                row[x] = *name++;
            }
            if (m == 2 && (j == 0 ? paged : j == 1 ? !typewriter : j == 2 ? show_ruler :
                           j == 3 && view_settings.paragraph_marks)) row[col+1] = '*';
            paint(j+1);
        }
        invalidate = 1;
        blank(TITLE);
        label(1,"Left/Right Menu   Up/Down Choose   Enter Select   Esc Cancel",TITLE);
        paint(last_row+2);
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
            if (mouse_x < col || mouse_x >= col+28 || mouse_y < 1 || mouse_y > n) return 0;
            return items[mouse_y-1].action;
        }
        if (c < 0 || c == 27 || c == MENU) return 0;
        if (c == 13 || c == 10) return items[i].action;
        if (c == HOME || c == END) i = c == HOME ? 0 : n-1;
        else if (c == UP || c == DOWN) {
            do i = (i + (c == UP ? n-1 : 1)) % n; while (!items[i].action);
        } else if (c == LEFT || c == RIGHT) {
            m = (m + (c == LEFT ? MENUS-1 : 1)) % MENUS;
            i = 0;
            display();
        } else if (c > 0 && c < 27) return c;
        else for (j = 0; j < n; ++j) {
            const char __far *p = items[j].name;
            while (*p && *p != '&') ++p;
            if (*p && (p[1] | 32) == (c | 32)) return items[j].action;
        }
    }
}

/* The compact ribbon lists cover the built-in faces and common sizes.
   F4 also accepts a typed half-point size. */
static int drop_list(int face, int value) {
    static const char *const fonts[] = {"Courier","Helvetica","Times"};
    static const unsigned char sizes[] = {8,9,10,11,12,14,16,18,20,24,28,36,48,72};
    int count = face ? 3 : sizeof sizes, x = face ? 8 : 31, width = face ? 14 : 11;
    int i, active = 0;
    for (i=0; i<count; ++i)
        if (face ? value/8 == i : sizes[i]*2 == value) active = i;
    invalidate = 1;
    for (;;) {
        int k;
        for (i=0; i<count; ++i) {
            int color = i == active ? CHOSEN : BAR;
            char text[12];
            saved_row(i+2);
            memset(row+x,' ',width);
            memset(ink+x,color,width);
            if (!face) points_write(text,sizes[i]*20);
            label(x+1,face ? fonts[i] : text,color);
            paint(i+2);
        }
        if (!graphics) at(active+2,x);
        flush();
        k = mouse_key();
        if (k == CLICK) {
            if (mouse_x < x || mouse_x >= x+width || mouse_y < 2 || mouse_y >= count+2) return MIXED;
            active = mouse_y-2;
        } else if (k == UP || k == DOWN) {
            active = (active+(k == UP ? count-1 : 1))%count;
            continue;
        } else if (k != 10 && k != 13) return MIXED;
        return face ? active*8 : sizes[active]*2;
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
        int old[LETTER_PROPERTIES], prop = k == 2 ? BOLD : k == 20 ? ITALIC : UNDERLINE;
        edit_letter_values(&ed, a, b, old);
        if (k == PICK_FONT || k == PICK_SIZE) {
            prop = k == PICK_FONT ? FONT_NUMBER : SIZE_HALF_POINTS;
            values[prop] = drop_list(k == PICK_FONT,old[prop]);
            if (values[prop] == MIXED) return EDIT_NOTHING;
        } else values[prop] = old[prop] != 1;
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
    int old_form = doc.text_form;
    struct stat st;
    strcpy(name, path);
    if (as || !*name) {
        if (!file_prompt("Save as (.doc/.txt) Tab Files", name)) return 0;
        if (!stat(name, &st)) {
            if (!S_ISREG(st.st_mode)) { message = "Choose a regular file."; return 0; }
            if (strcmp(name,path) && !confirm("Replace existing file?   Y Yes   N No")) return 0;
        } else if (errno != ENOENT) { message = "Cannot check file."; return 0; }
    }
    if (store_failed() || format_damage()) {
        message = "Read error. Check the original file before saving.";
        return 0;
    }
    if (strcmp(name, path)) {
        if (extension(name,"txt") && !old_form) {
            if (doc.length && !confirm("Plain text loses formatting and links. Save as text?   Y Yes   N No")) return 0;
            doc.text_form = usual_text_form() | TEXT_FROM_WORD;
        } else if (extension(name,"doc")) doc.text_form = 0;
    }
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
    if (opening && !file_prompt("Open  Tab Files", name)) return;
    if (may_leave()) load_file(name, 0);
}

/* Never overwrite an existing output or send a print job to a device. */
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
    char name[PATH_CAP] = "";
    if (k != CTRL('P')) {
        if (!file_prompt(k == PRINT_FILE ? "New .prn  Tab Files" : "New .pdf  Tab Files",name)) return;
        message = check_output(k,name);
        if (message) return;
    }
    message = "Laying out pages...   Esc Cancel export";
    display();
    forget_page();
    message = paper(k,graphics,path,name);
    if (!message && k != CTRL('P')) message = k == PRINT_FILE ? "Print file saved." : "PDF saved.";
    if (!graphics) send_text("\033[0m\033[2J\033[H");
    fmemset(screen,0,sizeof screen);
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
    if (y == last_row+2 && wide > BODY && (k == CLICK || (!selecting && !scrolling))) {
        selecting = scrolling = 0;
        if (!x || x == WIDTH-1) return x ? RIGHT : LEFT;
        pos = walk(&current,(x-1)*wide/BODY,0);
        goal = -1;
        edit_cursor_moved(&ed);
        return 0;
    }
    if (k == CLICK) {
        selecting = y >= FIRST && y <= last_row;
        scrolling = selecting && x == WIDTH-1;
        if (scrolling) {
            selecting = 0;
            return y == FIRST ? UP : y == last_row ? DOWN :
                   y < thumb ? PRIOR : y >= thumb_end ? NEXT : 0;
        }
    } else if (scrolling) {
        if (y <= FIRST+1) return TOP;
        if (y >= last_row-1) return BOTTOM;
        jump_to(line_containing(&layout, doc.length/(last_row-FIRST-2)*(y-FIRST-1)));
        return 0;
    }
    if (selecting && k == DRAG && (y < FIRST || y > last_row)) {
        if (mark == NONE) mark = pos;
        move_to(y < FIRST ? UP : DOWN);
    } else if (selecting && y >= FIRST && y <= last_row) {
        if (k == CLICK) mark = NONE;
        else if (mark == NONE) mark = pos;
        x = x ? x-1+pan : pan;
        if (paged) pos = page_click(x,y);
        else {
            TextLine l = line_from(&layout,top);
            int i;
            for (i=FIRST; i<y && !l.final; ++i) l = line_from(&layout,l.next);
            pos = i < y ? doc.length : walk(&l,x,0);
        }
        goal = -1;
        if (k == CLICK) press_text();
        edit_cursor_moved(&ed);
    } else if (k == CLICK) {
        if (!y && (x < 51 || x >= 73)) return MENU;
        if (y == 1) {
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
        if (y == 2 && !show_ruler && x >= 76) return CTRL('Q');
        if (y == 2 && show_ruler && !doc.text_form && x-1+pan > shift) {
            ruler_click = x-1+pan-shift;
            return RULER;
        }
    }
    return 0;
}

/* Keep the quick reference small. The package manual has the full list. */
static void help_box(int about) {
    static const char __far tips[][47] = {
        "F2 Draft/Layout    F4 Font    F5 Go to",
        "Ctrl-N New   Ctrl-O Open   Ctrl-W Save as",
        "Ctrl-P Preview  +/- Zoom  PgUp/PgDn Page",
        "Ctrl-K then arrows to select   Esc clears",
        "Ctrl-X Cut   Ctrl-C Copy   Ctrl-V Paste",
        "Ctrl-Z Undo  Ctrl-Y Redo   Ins Overtype",
        "Ctrl-F Find  F3 Next       Ctrl-R Replace",
        "Ctrl-B Bold  Ctrl-T Italic Ctrl-U Underline",
        "Tab opens the browser in filename prompts",
        "Electric Platen for ELKS",
        "Original author: ZeroBaud",
        "Word for DOS documents and plain text",
        "GNU GPL v3 or later     No warranty",
        "See man ep for shortcuts and file limits."
    };
    int i, y = 5;
    overlay(y++,about ? "About" : "Keys",NULL,1);
    for (i=about ? 9 : 0; i<(about ? 14 : 9); ++i) {
        int x;
        char text[47];
        for (x=0; x<46 && tips[i][x]; ++x) text[x] = tips[i][x];
        text[x] = 0;
        overlay(y++,text,NULL,0);
    }
    overlay(y,"Press a key to return",NULL,1);
    key();
}

/* Page ordinals follow Layout. An S, F or A prefix selects a section,
   footnote or annotation by its occurrence in document order. */
static void go_page(void) {
    char text[8] = "", *s = text;
    int kind = 0;
    unsigned long wanted = 0;
    uint32_t place = NONE;
    size_t i;
    if (!prompt("Page, S section, F footnote, A annotation",text,sizeof text)) return;
    if (*s && (*s < '0' || *s > '9')) kind = *s++ | 32;
    while (*s >= '0' && *s <= '9') wanted = wanted*10+*s++-'0';
    if (*s || !wanted || wanted > 65535UL || (kind && kind != 'f' && kind != 'a' && kind != 's')) {
        message = "Use a positive number, for example 3, S2, F1 or A4.";
        return;
    }
    if (!kind) {
        const Sheet *target;
        if (!pages) pages = sheets_begin(&doc);
        target = pages ? sheet_get_stoppable(pages,(unsigned)wanted-1,cancelled) : NULL;
        if (target) for (i=0; i<target->count; ++i) {
            const SheetPiece *p = target->pieces+i;
            if ((p->flags & (PIECE_HAS_TEXT|PIECE_IS_COPY|PIECE_IS_SOURCE)) == PIECE_HAS_TEXT) {
                place = p->start;
                break;
            }
        }
        if (!paged) forget_page();
    } else {
        if (kind == 's' && !--wanted) place = 0;
        for (i=0; wanted && i<doc.link_count; ++i) {
            const Link *link = doc.links+i;
            if (kind == 's' ? link->kind == SECTION_END :
                link->kind == NOTE_NUMBER && text_byte(&layout.text,link->place) == (kind == 'f' ? 5 : 4))
                if (!--wanted) place = link->place;
        }
    }
    if (place == NONE) message = "No matching destination.";
    else jump_to(place);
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
        overlay(4,caption,"Arrows or number",1);
        for (i=0; i<8; ++i) {
            saved_row(i+5);
            memset(row+14,' ',51);
            memset(ink+14,BAR,51);
            decimal(caption,128+i*16);
            label(17,caption,BAR);
            for (j=0; j<16; ++j) {
                int code = 128+i*16+j;
                row[23+2*j] = code;
                if (code == n) ink[23+2*j] = CHOSEN;
            }
            paint(i+5);
        }
        overlay(13,"Enter Insert","Esc Cancel",0);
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
    int extending = 0;
    load_view();
    typewriter = !view_settings.printed_breaks;
    paged = view_settings.layout;
    local_pc = pc_console();
    lines_hidden_progress = progress;
    lines_begin(&layout, &doc);
    lines_remember(&layout);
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
            extending = 0;
            k = click(k);
            if (!k) continue;
            if (k == MENU) { k = menu(heading()); display(); }
        } else if (k == MENU || k == 27) {
            if (k == 27 && mark != NONE) { mark = NONE; continue; }
            k = menu(0);
            display();
        }
        if (k < 0) break;
        if (k == HELP || k == ABOUT) { help_box(k == ABOUT); continue; }
        if ((k >= UP && k <= END) || k == PRIOR || k == NEXT || k == TOP || k == BOTTOM ||
            (k >= PREV_WORD && k <= NEXT_PARA)) {
            /* Ctrl-K stays latched. A Shift selection ends on the next
               unshifted move, as it does in the desktop editor. */
            if (shifted && mark == NONE) { mark = pos; extending = 1; }
            if (!shifted && extending) { mark = NONE; extending = 0; }
            move_to(k);
            if (extending && pos == mark) mark = NONE;
            continue;
        }
        extending = 0;
        goal = -1;
        switch (k) {
        case 0: continue;
        case CTRL('Q'): if (may_leave()) return; continue;
        case CTRL('N'): case CTRL('O'): change_file(k == CTRL('O')); continue;
        case MARK_ENTRY: case HEADING: result = mark_entry(k); invalidate = 1; break;
        case TOGGLE_LAYOUT:
            forget_page();
            paged = !paged;
            pan = 0;
            top = lines_back(&layout,line_containing(&layout,pos),4);
            continue;
        case MAKE_INDEX: case MAKE_TOC: forget_page(); result = generate_list(k); invalidate = 1; break;
        case CTRL('P'): case PDF_EXPORT: case PRINT_FILE: paper_command(k); continue;
        case CTRL('S'): case CTRL('W'): save_file(k == CTRL('W')); continue;
        case OVERTYPE: overtype = !overtype; edit_cursor_moved(&ed); continue;
        case SHOW_RULER: show_ruler = !show_ruler; continue;
        case BREAKS: case SHOW_ALL: case SEARCH_OPTIONS: case VIEW_OPTIONS:
            if (k == BREAKS) view_settings.printed_breaks = !view_settings.printed_breaks;
            else if (k == SHOW_ALL) {
                int all = view_settings.spaces && view_settings.tabs &&
                          view_settings.paragraph_marks && view_settings.hidden_text;
                view_settings.spaces = view_settings.tabs =
                    view_settings.paragraph_marks = view_settings.hidden_text = !all;
            } else options(k);
            if (k == VIEW_OPTIONS) fmemset(screen,0,sizeof screen);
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
        case GO_PAGE: go_page(); continue;
        case CTRL('G'): case GO_LINE: go_to(k == GO_LINE); continue;
        case WORD_COUNT: word_count(); continue;
        case ATTACH: case APPLY_STYLE: case DETACH: case DEFINE_STYLE:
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
        case CTRL('L'): case PAGE: case COLUMN: case SECTION:
            if (doc.text_form) { message = "Breaks need a Word for DOS .doc file."; continue; }
            if (k == SECTION) {
                int which = ask("Section   Enter Next page   S Same page   O Odd page   E Even page");
                if (which != 10 && which != 13 && (which|32) != 's' &&
                    (which|32) != 'o' && (which|32) != 'e') continue;
                which |= 32;
                result = insert_break(&ed,&pos,a,b,which == 's' ? BREAK_SAME_PAGE :
                    which == 'o' ? BREAK_ODD_PAGE : which == 'e' ? BREAK_EVEN_PAGE : BREAK_NEXT_PAGE);
            } else result = insert_break(&ed,&pos,a,b,k == COLUMN ? BREAK_COLUMN : BREAK_PAGE);
            break;
        case RULER: case FONT: case PARAGRAPH: case TABS: case BORDER: case HEADER: case FRAME:
        case MARGINS: case COLUMNS: case PAGE_NUMBERS:
            result = settings(k);
            keep = 1;
            break;
        case CTRL('K'): mark = mark == NONE ? pos : NONE; continue;
        case CTRL('A'): edit_select_all(&ed, pos, &mark, &pos); edit_cursor_moved(&ed); continue;
        case CTRL('Z'): result = edit_undo(&ed,&pos); break;
        case CTRL('Y'): result = edit_redo(&ed,&pos); break;
        case CTRL('C'): case CTRL('X'):
            if (a == b) { message = "Press Ctrl-K and move to select text first."; continue; }
            result = k == 3 ? edit_copy(&ed,a,b) : edit_cut(&ed,&pos,a,b);
            break;
        case CTRL('V'): result = edit_paste(&ed,&pos,a,b); break;
        case CTRL('B'): case CTRL('T'): case CTRL('U'):
        case PICK_FONT: case PICK_SIZE:
        case CENTER: case FLUSH_LEFT: case FLUSH_RIGHT: case JUSTIFY:
            result = style(k,a,b); keep = 1; break;
        case 8: case 127: case DEL: case CTRL('D'):
            result = a != b ? edit_erase(&ed,&pos,a,b) :
                (k == DEL || k == 4) ? edit_delete(&ed,&pos) : edit_backspace(&ed,&pos);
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
    if (argc >= 2 && (!strcmp(argv[1],"-g") || !strcmp(argv[1],"-ega"))) {
        graphics = 1;
        ega = argv[1][1] == 'e';
        if (!ega) last_row = CGA_LAST;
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
        (destination && (graphics || strlen(destination) >= PATH_CAP)))
        problem = "Usage: ep [-g|-ega] [file]\r\n       ep [-g|-ega] -p file\r\n       ep -p file new.pdf|new.prn\r\n       ep -i|-t file.doc new.doc";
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
            if (graphics && !cga_open()) problem = "Graphics need a matching adapter and free tty1 in 80-column color mode.";
            else {
                if (!graphics) send_text("\033[0m\033[2J");
                if (job) problem = paper(job,graphics,path,NULL);
                else {
                    interactive = 1;
                    mouse_start(last_row+3);
                    run();
                    mouse_end();
                }
                if (graphics) cga_close();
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
