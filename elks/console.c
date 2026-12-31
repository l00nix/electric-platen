/* Electric Platen for an 80 by 25 ELKS console. One document per process.
 * Positions are original document byte offsets, including both bytes of CR LF. */
#include "screen_cga.h"
#include "edit.h"
#include "lines.h"
#include "store.h"
#include "word_file.h"
#include "text_file.h"
#include "properties.h"
#include "view_settings.h"
#include <errno.h>
#include <signal.h>
#include <string.h>
#include <termios.h>
#include <unistd.h>
#include <sys/select.h>
#include <sys/stat.h>

enum { WIDTH = 79, ROWS = 25, BODY = 78 };
static int last_row = 22;
enum { UP = 256, DOWN, RIGHT, LEFT, HOME, END, DEL, PRIOR, NEXT, MENU, HELP,
       CENTER, FLUSH_LEFT, FLUSH_RIGHT, JUSTIFY, TOP, BOTTOM };
static int graphics;
#define CTRL(c) ((c) & 31)
#define NONE 0xffffffffUL
static Editor ed;
#define doc (ed.document)
ViewSettings view_settings;
static LineBreaker layout;
static TextLine current;
static uint32_t pos, top, mark = NONE;
static int cy, cx, pan, goal = -1;
static const char *path, *message;
static struct termios saved;
static volatile int stopped;
static char output[512];
static unsigned used;
static unsigned char input_bytes[32];
static unsigned next_byte, received;
static int invalidate = 1;
static unsigned char screen[ROWS][WIDTH], colors[ROWS][WIDTH];
static unsigned char row[WIDTH], ink[WIDTH];
static const char *const pen[] = {
    [NORMAL] = "\033[0;37;44m", [BRIGHT] = "\033[0;37;44;1m",
    [UNDER] = "\033[0;36;44;1m", [EMPHASIS] = "\033[0;33;44;1m",
    [SELECTED] = "\033[0;30;47m", [BAR] = "\033[0;30;47m",
    [TITLE] = "\033[0;37;40;1m", [GUIDE] = "\033[0;36;44m", [CHOSEN] = "\033[0;37;40;1m"
};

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

/* Queue a string. */
static void send_text(const char *s) { while (*s) emit(*s++); }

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

/* On real CGA, the important case is one new letter on one line. */
static void paint(int y) {
    int x = 0, end = WIDTH, last = -1;
    while (x < end && screen[y][x] == row[x] && colors[y][x] == ink[x]) ++x;
    if (x == end) return;
    while (screen[y][end-1] == row[end-1] && colors[y][end-1] == ink[end-1]) --end;
    if (graphics) {
        if (y == 0 || y == last_row+1) cga_draw(WIDTH, y, ' ', BAR);
        for (; x < end; ++x) {
            if (screen[y][x] == row[x] && colors[y][x] == ink[x]) continue;
            screen[y][x] = row[x];
            colors[y][x] = ink[x];
            cga_draw(x, y, row[x], ink[x]);
        }
        return;
    }
    at(y, x);
    while (x < end) {
        if (ink[x] != last) send_text(pen[last = ink[x]]);
        colors[y][x] = ink[x];
        emit(screen[y][x] = row[x]);
        ++x;
    }
}

/* Mark the terminal for restoration outside the signal handler. */
static void stop(int sig) { (void)sig; stopped = 1; }

/* Read the tail of a function key, allowing a single Escape to cancel. */
static int get_byte(int tail) {
    int count;
    if (stopped) return -1;
    if (next_byte < received) return input_bytes[next_byte++];
    if (tail) {
        fd_set input;
        struct timeval wait = {0, 180000};
        FD_ZERO(&input); FD_SET(0, &input);
        if (select(1, &input, NULL, NULL, &wait) <= 0) return 27;
    }
    flush();
    count = read(0, input_bytes, sizeof input_bytes);
    if (count > 0) {
        next_byte = 1;
        received = count;
        return input_bytes[0];
    }
    stopped = 1;
    return -1;
}

/* ELKS sends ESC a through ESC j, terminals usually send CSI number tilde. */
static int key(void) {
    int c = get_byte(0), n = 0;
    if (c != 27) return c;
    c = get_byte(1);
    if (c == '[' || c == 'O') {
        c = get_byte(1);
        if (c == '[') return get_byte(1) == 'A' ? HELP : 0;
        while (c >= '0' && c <= '9') {
            n = (n % 100) * 10 + c - '0';
            c = get_byte(1);
        }
        if (c == ';') {
            do c = get_byte(1); while (c >= '0' && c <= '9');
        }
        if (c == '~') {
            switch (n) {
            case 1: case 7: return HOME;
            case 4: case 8: return END;
            case 3: return DEL;
            case 5: return PRIOR;
            case 6: return NEXT;
            case 11: return HELP;
            case 21: return MENU;
            default: return 0;
            }
        }
    }
    switch (c) {
    case 'A': return UP;
    case 'B': return DOWN;
    case 'C': return RIGHT;
    case 'D': return LEFT;
    case 'H': return HOME;
    case 'F': return END;
    case 'j': case '0': return MENU;
    case 'a': case 'P': return HELP;
    default: return 27;
    }
}

/* Return the two endpoints of the current selection in reading order. */
static uint32_t begin(void) { return mark < pos ? mark : pos; }
/* The end lies just beyond the selected text. */
static uint32_t finish(void) { return mark != NONE && mark > pos ? mark : pos; }

/* Map saved attributes to high-contrast text cells. */
static int appearance(unsigned fmt) {
    size_t len;
    const uint8_t *data = format_bytes(LETTER_FORMATS, fmt, &len);
    unsigned look = letter_look(data, len);
    if (graphics) return (look & LOOK_BOLD ? BRIGHT : 0) |
        (look & LOOK_ITALIC ? EMPHASIS : 0) |
        (look & (LOOK_UNDERLINE | LOOK_DOUBLE_UNDERLINE) ? UNDER : 0);
    if (look & (LOOK_UNDERLINE | LOOK_DOUBLE_UNDERLINE)) return UNDER;
    if (look & LOOK_ITALIC) return EMPHASIS;
    return look & LOOK_BOLD ? BRIGHT : NORMAL;
}

/* Use the same tab and alignment calculations for cursor motion and display. */
static uint32_t walk(const TextLine *line, int target, int draw) {
    LineWalk step;
    uint32_t p, until = 0, a = begin(), b = finish();
    int x, style = NORMAL;
    walk_begin(&step, line);
    for (p = line->start; p < line->end; ++p) {
        int ch;
        x = WALK_COLUMN(&step);
        if (!draw && (target >= 0 ? x >= target : p == pos)) break;
        ch = text_byte(&layout.text, p);
        if (draw && x >= pan && x < pan + BODY) {
            int col = 1+x-pan;
            if (p >= until) style = appearance(letter_format_at(&layout.text, p, &until));
            int color = style;
            if (p >= a && p < b) color = graphics ? style | SELECTED : SELECTED;
            const char *field = ch < 32 ? field_value(&layout,p,ch) : NULL;
            if (field) label(col,field,color);
            else {
                row[col] = ch == LETTER_TAB ? ' ' : ch >= 32 && ch < 127 ? ch : '?';
                ink[col] = color;
            }
        }
        walk_letter(&layout, &step, p, ch);
    }
    if (target < 0 && !draw) cx = WALK_COLUMN(&step);
    if (target >= 0 && p == line->next && p > line->start && !line->final) --p;
    return p;
}

/* Keep the caret on screen. Recalculate wrapping from the paragraph when
 * moving back or editing at the top of a scrolled page. */
static void locate(void) {
    int y;
    if (top > pos) top = lines_back(&layout, line_containing(&layout, pos), 4);
    for (;;) {
        uint32_t p = top;
        for (y = FIRST; y <= last_row; ++y) {
            current = line_from(&layout, p);
            if (current.final || pos < current.next || current.next <= p) {
                cy = y;
                walk(&current, -1, 0);
                if (cx < pan || cx >= pan+BODY) pan = cx < BODY ? 0 : cx-BODY+6;
                return;
            }
            p = current.next;
        }
        {
            uint32_t here = line_containing(&layout, pos);
            uint32_t above = lines_back(&layout, here, last_row-FIRST-3);
            top = above > top ? above : p;
        }
    }
}

/* Draw only the visible draft. No full-document or per-paragraph allocation. */
static void display(void) {
    int y, i, values[LETTER_PROPERTIES];
    static uint32_t previous[ROWS], old_size;
    static int old_pan, selected;
    uint32_t p, from, behind;
    int changed = edit_changes(&ed, &from, &behind);
    locate();
    p = top;
    if (old_pan != pan || selected || mark != NONE) invalidate = 1;
    edit_letter_values(&ed, pos, pos, values);
    blank(BAR);
    label(1, "File   Edit   Format   Help", BAR);
    label(34, " Electric Platen ", TITLE);
    label(54, path, BAR);
    if (edit_unsaved(&ed)) row[78] = '*';
    paint(0);
    blank(TITLE);
    label(1, doc.text_form ? "Text" : "DOC", TITLE);
    label(12, " Bold ", values[BOLD] ? BAR : TITLE);
    label(20, " Italic ", values[ITALIC] ? BAR : TITLE);
    label(30, " Underline ", values[UNDERLINE] ? BAR : TITLE);
    label(45, "Draft", TITLE);
    if (mark != NONE) label(54, " Selecting ", BAR);
    label(73, "INS", TITLE);
    paint(1);
    blank(GUIDE);
    for (i = 1; i <= BODY; ++i) {
        int c = i + pan;
        row[i] = c%10 == 0 ? '0'+c/10%10 : c%5 == 0 ? '+' : '-';
    }
    paint(2);
    /* When a paragraph stops moving, later rows still have the same contents.
     * Never reuse an old row across a selection change, pan or open menu. */
    for (y = FIRST; y <= last_row; ++y) {
        uint32_t old = previous[y];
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
            walk(&l, 0, 1);
            p = l.final || l.next <= p ? NONE : l.next;
        }
        paint(y);
    }
    old_pan = pan;
    selected = mark != NONE;
    old_size = doc.length;
    invalidate = 0;
    blank(BAR);
    label(1, message ? message : "F10 Menu   ^S Save   ^Q Quit   ^K Mark   ^Z Undo   ^B Bold   ^U Underline", BAR);
    paint(last_row+1);
    blank(TITLE);
    label(1, "Original author: ZeroBaud", TITLE);
    label(32, "GPLv3+   No warranty", TITLE);
    label(65, "ELKS   8086", TITLE);
    paint(last_row+2);
    if (!graphics) at(cy, 1+cx-pan);
    flush();
}

/* Positions just across a paragraph mark skip both bytes. */
static void move_to(int k) {
    uint32_t p = pos, size = doc.length;
    int vertical = k == UP || k == DOWN || k == PRIOR || k == NEXT;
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
        if (k == LEFT && p) {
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
    pos = p > size ? size : p;
    edit_cursor_moved(&ed);
}

typedef struct { const char *name; int action; } Item;
static const Item commands[][10] = {
    {{"Save      ^S",19},{"Quit      ^Q",17},{NULL,0}},
    {{"Undo      ^Z",26},{"Redo      ^Y",25},{"Mark      ^K",11},{"Copy      ^C",3},
     {"Cut       ^X",24},{"Paste     ^V",22},{"Select all ^A",1},{"Top",TOP},{"Bottom",BOTTOM},{NULL,0}},
    {{"Bold      ^B",2},{"Italic    ^T",20},{"Underline ^U",21},{"Left",FLUSH_LEFT},
     {"Center",CENTER},{"Right",FLUSH_RIGHT},{"Justify",JUSTIFY},{NULL,0}},
    {{"Keys      F1",HELP},{"About",HELP},{NULL,0}}
};

/* A pull-down occupies only a few rows. Repurpose the display cache when
 * changing menus so that the underlying document is restored on dismissal. */
static int menu(void) {
    static const int columns[] = {1, 8, 15, 24};
    int m = 0, i = 0;
    for (;;) {
        int j, n = 0, c, col = columns[m];
        const Item *items = commands[m];
        while (items[n].name) ++n;
        for (j = 0; j < n; ++j) {
            int attr = j == i ? CHOSEN : BAR;
            memcpy(row, screen[j+1], WIDTH);
            memcpy(ink, colors[j+1], WIDTH);
            label(col, "                 ", attr);
            label(col+1, items[j].name, attr);
            paint(j+1);
        }
        invalidate = 1;
        if (!graphics) at(i+1, col);
        c = key();
        if (c < 0 || c == 27 || c == MENU) return 0;
        if (c == 13 || c == 10) return items[i].action;
        if (c == UP || c == DOWN) i = (i + (c == UP ? n-1 : 1)) % n;
        else if (c == LEFT || c == RIGHT) {
            m = (m + (c == LEFT ? 3 : 1)) % 4;
            i = 0;
            display();
        } else if (c > 0 && c < 27) return c;
        else for (j = 0; j < n; ++j)
            if (items[j].name[0] == c || items[j].name[0]+32 == c) return items[j].action;
    }
}

/* Apply only the requested property. Plain text cannot store formatting. */
static int style(int k, uint32_t a, uint32_t b) {
    int values[MOST_PROPERTIES], i;
    if (doc.text_form) { message = "Formatting needs a Word for DOS .doc file."; return 0; }
    for (i = 0; i < MOST_PROPERTIES; ++i) values[i] = MIXED;
    if (k >= CENTER) {
        values[ALIGNMENT] = k == CENTER ? ALIGN_CENTER : k == FLUSH_LEFT ? ALIGN_LEFT :
                            k == FLUSH_RIGHT ? ALIGN_RIGHT : ALIGN_JUSTIFIED;
        return edit_format_paragraphs(&ed, pos, a, b, values);
    } else {
        int old[LETTER_PROPERTIES], prop = k == 2 ? BOLD : k == 20 ? ITALIC : UNDERLINE;
        edit_letter_values(&ed, a, b, old);
        values[prop] = old[prop] != 1;
        return edit_format_letters(&ed, pos, a, b, values);
    }
}

/* A bad read must never become a shorter, successfully saved document. */
static int save_file(void) {
    if (store_failed() || format_damage()) {
        message = "Read error. Check the original file before saving.";
        return 0;
    }
    if (!word_save(&doc, path, 1, &message)) return 0;
    sync();
    edit_saved(&ed);
    message = "Saved";
    return 1;
}

/* All destructive exits require an explicit answer when the buffer is dirty. */
static int quit(void) {
    int k;
    if (!edit_unsaved(&ed)) return 1;
    message = "Save changes?   Y Save and exit   N Discard   Esc Cancel";
    display();
    k = key();
    message = NULL;
    if (k == 'y' || k == 'Y') return save_file();
    return k == 'n' || k == 'N';
}

/* Route keyboard commands to the original editing engine. */
static void run(void) {
    view_settings.hidden_text = 1;
    lines_begin(&layout, &doc);
    lines_remember(&layout);
    while (!stopped) {
        uint32_t a = begin(), b = finish();
        int k, result = EDIT_NOTHING, keep = 0;
        display();
        if (graphics) cga_cursor(1+cx-pan, cy);
        k = key();
        if (graphics) cga_cursor(1+cx-pan, cy);
        message = NULL;
        if (k == MENU || k == 27) {
            if (k == 27 && mark != NONE) { mark = NONE; continue; }
            k = menu();
        }
        if (k < 0) break;
        if (k == HELP) {
            message = "Arrows move   ^K then arrows select   ^X Cut   ^C Copy   ^V Paste   ^Y Redo";
            continue;
        }
        if ((k >= UP && k <= END) || k == PRIOR || k == NEXT || k == TOP || k == BOTTOM) {
            move_to(k); continue;
        }
        goal = -1;
        switch (k) {
        case 0: continue;
        case CTRL('Q'): if (quit()) return; continue;
        case CTRL('S'): save_file(); continue;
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
        case CENTER: case FLUSH_LEFT: case FLUSH_RIGHT: case JUSTIFY:
            result = style(k,a,b); keep = 1; break;
        case 8: case 127: case DEL: case CTRL('D'):
            result = a != b ? edit_erase(&ed,&pos,a,b) :
                (k == DEL || k == 4) ? edit_delete(&ed,&pos) : edit_backspace(&ed,&pos);
            break;
        case 13: case 10: result = edit_enter_over(&ed,&pos,a,b); break;
        default:
            if (k != 9 && (k < 32 || k > 126)) continue;
            result = edit_letter_over(&ed,&pos,a,b,k);
            /* Drain a burst of printable input before recalculating the screen.
             * Special keys must still see the new cursor and line breaks. */
            while (result == EDIT_DONE && next_byte < received &&
                   input_bytes[next_byte] >= 32 && input_bytes[next_byte] < 127)
                result = edit_letter(&ed,&pos,input_bytes[next_byte++]);
        }
        if (result < 0) {
            message = result == EDIT_NO_ROOM ? "No room. Check memory and disk space." : "Cannot change this text.";
        }
        if (result != EDIT_NOTHING) {
            if (!keep) mark = NONE;
            lines_begin(&layout, &doc);
            if (top) top = line_containing(&layout, top > pos ? pos : top);
        }
    }
}

/* One file per session keeps the DOS-style command line small. */
int main(int argc, char **argv) {
    struct termios raw;
    Document d;
    struct stat st;
    const char *problem = NULL;
    int ok = 0;
    if (argc == 3 && !strcmp(argv[1], "-g")) {
        graphics = 1;
        last_row = CGA_LAST;
        ++argv;
        --argc;
    }
    if (argc != 2 || !*argv[1] || *argv[1] == '-' || strlen(argv[1]) > 240) {
        problem = "Usage: ep [-g] file.doc | file.txt";
    } else if (tcgetattr(0, &saved) || !isatty(1)) problem = "Requires an 80x25 console.";
    else if (!store_open(12) || !formats_open()) problem = "Not enough memory.";
    else {
        path = argv[1];
        if (!stat(path, &st)) {
            if (!S_ISREG(st.st_mode)) problem = "Please specify a regular file.";
            else {
                ok = document_open(&d,path,&problem);
                if (ok && d.text_form) {
                    size_t n = strlen(path);
                    if (n >= 4 && path[n-4] == '.' && (path[n-3]|32) == 'd' &&
                        (path[n-2]|32) == 'o' && (path[n-1]|32) == 'c') {
                        problem = "Not a Word for DOS document. Use .txt for plain text.";
                        ok = 0;
                    }
                }
            }
        } else if (errno == ENOENT) ok = document_new(&d,path);
        else problem = "Cannot open file.";
    }
    if (ok) {
        editor_begin(&ed,&d);
        raw = saved;
        raw.c_lflag &= ~(ECHO | ICANON | ISIG | IEXTEN);
        raw.c_iflag &= ~(IXON | IXOFF | ICRNL | INLCR | IGNCR);
        raw.c_oflag &= ~OPOST;
        raw.c_cc[VMIN] = 1;
        raw.c_cc[VTIME] = 0;
        signal(SIGHUP,stop); signal(SIGTERM,stop); signal(SIGINT,stop);
        if (!tcsetattr(0,TCSANOW,&raw)) {
            if (graphics && !cga_open()) problem = "CGA requires a free local tty1 in 80-column color text mode.";
            else {
                if (!graphics) send_text("\033[0m\033[2J");
                run();
                if (graphics) cga_close();
                send_text("\033[0m\033[2J\033[H"); flush();
            }
            tcsetattr(0,TCSANOW,&saved);
        } else problem = "Cannot set terminal mode.";
        clipping_free();
        editor_free(&ed);
    } else if (!problem) problem = "Cannot create document.";
    formats_close();
    store_close();
    if (problem) { send_text(problem); send_text("\r\n"); flush(); }
    return problem || stopped;
}
