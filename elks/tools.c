/* ELKS Draft tools. The document stays in the upstream store. */
#pragma code_seg("EP_TOOLS", "FAR_DATA")
#include "commands.h"
#include <fcntl.h>
#include <unistd.h>
#include "search.h"
#include "codepage.h"
#include "insert.h"
#include "picture_file.h"
#include "properties.h"
#include "paths.h"
#include "formats.h"
#include <sys/stat.h>
#include "memory.h"
#include <string.h>
#include <time.h>

int match_case, whole_word, backwards;
static char wanted[LONGEST_SEARCH+1], replacement[LONGEST_SEARCH+1];
static char report[80];

/* Keep the result available for the next redraw. */
void show_number(const char *what, uint32_t n) {
    strcpy(report, what);
    decimal(report + strlen(report), n);
    message = report;
}

/* Use the same definition of a line as the screen. Paragraph numbers
   ignore wrapping. The final empty paragraph is a valid destination. */
void go_to(int line) {
    char text[10] = "";
    if (prompt(line ? "Draft line" : "Paragraph", text, sizeof text)) go_to_text(text,line);
}

/* Accept the same destination in the Go To box and Utilities. */
void go_to_text(const char *s, int line) {
    uint32_t n = 0, place = 0;
    for (; *s; ++s) {
        if (*s < '0' || *s > '9') { n = 0; break; }
        n = n * 10 + *s - '0';
    }
    if (!n) { message = "Enter a number starting at 1."; return; }
    while (--n) {
        uint32_t next;
        if (line) {
            TextLine row = line_from(&layout, place);
            next = row.final ? place : row.next;
        } else {
            next = paragraph_next(&layout.text, place);
            if (next == ed.document.length && !starts_paragraph(&layout.text, next)) break;
        }
        if (next <= place || next > ed.document.length) break;
        place = next;
    }
    if (n) message = "Beyond the end of the document.";
    else jump_to(place);
}

/* The compact input field accepts DOC bytes. Search folds case in the
   document's own code page and handles matches crossing store pages. */
static void query_text(SearchText *out, const char *s) {
    out->length = 0;
    while (*s) out->letters[out->length++] = (uint16_t)letter_from_byte(*s++,ed.document.code_page);
}

/* A single replacement selects its match for confirmation. A replace-all
   remains one undo step, even if the new text contains the search string. */
int search_command(int k) {
    int replace = k == CTRL('R') || k == REPLACE_ALL;
    int wrapped, result = EDIT_NOTHING;
    uint32_t found;
    char query[LONGEST_SEARCH+1];
    Search *search;
    strcpy(query, wanted);
    if ((k != FIND_NEXT && k != FIND_PREVIOUS) || !*query) {
        /* Offer a short selection using the document's own character set.
           Leave the last query in place for fields or multiple paragraphs. */
        uint32_t at = begin(), end = finish();
        if (end > at && end-at <= LONGEST_SEARCH) {
            int n = 0;
            while (at < end && text_byte(&layout.text,at) >= 32)
                query[n++] = text_byte(&layout.text,at++);
            if (at == end) query[n] = 0;
            else strcpy(query,wanted);
        }
        if (!query_prompt("Find", query, sizeof query) || !*query) return result;
        if (replace) {
            char next[LONGEST_SEARCH+1];
            strcpy(next, replacement);
            if (!query_prompt("Replace with", next, sizeof next)) return result;
            strcpy(replacement, next);
        }
        strcpy(wanted, query);
    }
    search = memory_resize(NULL, sizeof *search);
    if (!search) return EDIT_NO_ROOM;
    memset(search, 0, sizeof *search);
    search->match_case = match_case;
    search->whole_word = whole_word;
    search->up = backwards ^ (k == FIND_PREVIOUS);
    query_text(&search->wanted, wanted);
    if (replace) query_text(&search->replacement, replacement);
    if (k == REPLACE_ALL) {
        long count = search_replace_all(search, &ed, &pos);
        if (count < 0) result = (int)count;
        else {
            show_number("Replacements  ", count);
            if (count) result = EDIT_DONE;
        }
    } else if (search_find(search, &ed.document, (replace ^ search->up) ? begin() : finish(), &found, &wrapped)) {
        jump_to(found + search->wanted.length);
        mark = found;
        if (replace) {
            int choice;
            display();
            choice = ask("Replace selection?   Y Yes   N Skip   Esc Cancel");
            if (choice == 'y' || choice == 'Y')
                result = search_replace(search, &ed, &pos, found, pos);
            else if (choice == 'n' || choice == 'N') {
                if (search->up) pos = found;
                mark = NONE;
                message = "Skipped.   F3 Next";
            }
        } else message = wrapped ? (search->up ? "Wrapped to end.   F3 Next" : "Wrapped to start.   F3 Next") : "Found.   F3 Next";
    } else message = "Text not found.";
    memory_free(search);
    return result;
}

/* Bookmark names in the document have a byte count and no terminator. */
static size_t name_text(char *name, uint16_t number) {
    size_t n;
    const uint8_t *bytes = format_bytes(NAMES,number,&n);
    if (n > LONGEST_BOOKMARK_NAME) n = 0;
    if (n) memcpy(name,bytes,n);
    name[n] = 0;
    return n;
}

/* Read the start links in document order. No second table of names is needed. */
static int choose_bookmark(char *name) {
    int selected = 0;
    for (;;) {
        int j, count = 0, first = selected/10*10;
        uint16_t names[10];
        size_t i;
        dialog_title(4,"Bookmarks");
        for (i=0; i<ed.document.link_count; ++i) {
            const Link *link = ed.document.links+i;
            if (link->kind != BOOKMARK_START) continue;
            if (count >= first && count < first+10) {
                char sample[21];
                size_t n = name_text(name,link->name);
                for (j=0; j<20; ++j) {
                    int c = text_byte(&layout.text,link->place+j);
                    if (c < 32) break;
                    sample[j] = c;
                }
                sample[j] = 0;
                overlay(5+count-first,name,n > 24 ? NULL : sample,count == selected);
                names[count-first] = link->name;
            }
            ++count;
        }
        if (!count) { message = "No bookmarks."; return 0; }
        for (j=count-first; j<10; ++j) overlay(5+j,"",NULL,0);
        j = list_move(&selected,count);
        if (j < 0) return 0;
        if (j > 0) return name_text(name,names[selected-first]) != 0;
    }
}

/* Work directly with the two stored ends of a named bookmark. */
static int bookmark(int k) {
    char name[LONGEST_BOOKMARK_NAME+1] = "";
    uint32_t a = NONE, b = NONE;
    size_t i;
    int answer = entry(k == BOOKMARK ? "Set bookmark  Tab List" :
                       k == REMOVE_MARK ? "Delete bookmark  Tab List" : "Go to bookmark  Tab List",
                       name,sizeof name,2);
    if (!answer || (answer == 9 && !choose_bookmark(name))) return EDIT_NOTHING;
    if (answer == 9 && k != GOTO_MARK) {
        int c = ask(k == REMOVE_MARK ? "Delete bookmark? Y/N" : "Move bookmark? Y/N");
        if (c != 'y' && c != 'Y') return EDIT_NOTHING;
    }
    message = bookmark_problem(name);
    if (message) return EDIT_NOTHING;
    for (i=0; i<ed.document.link_count; ++i) {
        const Link *link = ed.document.links+i;
        if (link->kind > BOOKMARK_END || !same_bookmark(link->name,name)) continue;
        if (link->kind == BOOKMARK_START) a = link->place;
        else b = link->place;
    }
    if (k == BOOKMARK) return bookmark_set(&ed,pos,begin(),finish(),name);
    if (a == NONE) { message = "Bookmark not found."; return EDIT_NOTHING; }
    if (k == REMOVE_MARK) return bookmark_delete(&ed,pos,name);
    jump_to(a);
    if (b != NONE && a != b) mark = b;
    return EDIT_NOTHING;
}

/* Keep the last accepted initials and date/time choices for this session.
   The stamp is ordinary note text, so reopening never changes its date. */
static int annotation(void) {
    static const char *const caption[] = {
        "No stamp  Tab changes  Initials", "Date  Tab changes  Initials",
        "Time  Tab changes  Initials", "Date and time  Tab changes  Initials"
    };
    static char last[LONGEST_ANNOTATION_MARK+1];
    static int choice;
    char initials[sizeof last], stamp[40], *p = stamp;
    int what = choice, answer;
    strcpy(initials,last);
    for (;;) {
        answer = entry(caption[what],initials,sizeof initials,2);
        if (!answer) return EDIT_NOTHING;
        if (answer != 9) break;
        what = (what+1) & 3;
    }
    strcpy(last,initials);
    choice = what;
    if (what) {
        time_t now = time(NULL);
        struct tm *clock = localtime(&now);
        if (!clock) { message = "Clock unavailable."; return EDIT_NOTHING; }
        if (*initials) *p++ = ',';
        *p++ = ' ';
        if (what & CLOCK_DATE) {
            p = decimal(p,clock->tm_mon+1);
            *p++ = '/';
            p = decimal(p,clock->tm_mday);
            *p++ = '/';
            p = decimal(p,clock->tm_year+1900);
        }
        if (what & CLOCK_TIME) {
            if (what & CLOCK_DATE) { *p++ = ','; *p++ = ' '; }
            p = decimal(p,clock->tm_hour % 12 ? clock->tm_hour % 12 : 12);
            *p++ = ':';
            if (clock->tm_min < 10) *p++ = '0';
            p = decimal(p,clock->tm_min);
            strcpy(p,clock->tm_hour < 12 ? " AM" : " PM");
            p += 3;
        }
    }
    *p++ = ' ';
    *p = 0;
    return insert_note(&ed,&pos,finish(),initials,stamp);
}

/* Insert from an existing file, or add a note behind the selection.
   From a note use the same command to return to its reference. */
int insert_command(int k) {
    uint32_t place = pos;
    if (k == FILE_INSERT) {
        char file[241] = "";
        struct stat st;
        if (!file_prompt("Insert File",file)) return EDIT_NOTHING;
        if (stat(file,&st) || !S_ISREG(st.st_mode)) {
            message = "Choose an existing regular file.";
            return EDIT_NOTHING;
        }
        return insert_file(&ed,&pos,begin(),finish(),file,&message);
    }
    if (ed.document.text_form) {
        message = "Notes and bookmarks need a .doc file.";
        return EDIT_NOTHING;
    }
    if (k == BOOKMARK || k == REMOVE_MARK || k == GOTO_MARK) return bookmark(k);
    if (k == OTHER_END || note_around(&ed,pos)) {
        if (note_other_end(&ed,&place)) jump_to(place);
        else message = "Move next to a note number first.";
        return EDIT_NOTHING;
    }
    if (k == ANNOTATION) return annotation();
    return insert_note(&ed,&pos,finish(),NULL," ");
}

/* Store a DOS-compatible link, keeping the original image on disk. */
int add_picture(char *document) {
    char file[260], name[16] = "", size[16] = "2in";
    PictureFile picture;
    int width;
    int32_t height;
    if (!*document || ed.document.text_form) {
        message = "Save as a .doc file beside the picture first.";
        return EDIT_NOTHING;
    }
    if (!prompt("Picture beside DOC (.scr/.pcx)",name,sizeof name) || !*name) return EDIT_NOTHING;
    if (!linked_picture(document,name,file,sizeof file) || !picture_read(&picture,file) ||
        (picture.kind != picture_kinds[0] && picture.kind != picture_kinds[1]) ||
        !picture.across || !picture.down) {
        message = "Cannot read this SCR or PCX picture.";
        return EDIT_NOTHING;
    }
    if (!prompt("Width (in/cm/pt)",size,sizeof size)) return EDIT_NOTHING;
    if (!measurement_read(size,"in",&width) || width <= 0 || width > 31680 ||
        !(height = ((long)width*picture.down+picture.across/2)/picture.across) || height > 31680) {
        message = "Invalid picture size.";
        return EDIT_NOTHING;
    }
    return insert_picture(&ed,&pos,begin(),finish(),name,picture.kind,width,height,&message);
}

/* Add hidden Word marks in Draft. Marking and removing a heading work
   on a single paragraph or on every paragraph in a selection. */
int mark_entry(int k) {
    char words[3*LONGEST_WORDS+1], parent[LONGEST_WORDS+1] = "";
    uint32_t moved = 0, a = begin(), b = finish();
    if (ed.document.text_form) {
        message = "Entry marks need a .doc file.";
        return EDIT_NOTHING;
    }
    if (k == HEADING) {
        decimal(words,heading_level(&ed,pos));
        if (!prompt("Heading level 1-9, 0 removes",words,2)) return EDIT_NOTHING;
        if (*words < '0' || *words > '9') return PROBLEM_RANGE;
        return set_heading_level(&ed,&pos,a,b,*words-'0',&message);
    }
    words_at_cursor(&ed,a,b,words,sizeof words);
    if (!prompt("Index entry",words,sizeof words) || !*words ||
        !prompt("Under (optional)",parent,sizeof parent)) return EDIT_NOTHING;
    return mark_index_entry(&ed,&pos,a,words,parent,&moved,&message);
}

/* Read only the installed ep.1. Its short source lines are already wrapped
   to the width of the manual window, with just four formatting directives. */
typedef struct {
    int fd, at, used;
    char data[256];
} Manual;

/* Return a single screen row. Ignore long tails rather than overrun a pane. */
static int manual_line(Manual *m, char *text) {
    int n = 0;
    for (;;) {
        char c;
        if (m->at >= m->used) {
            m->at = 0;
            m->used = read(m->fd,m->data,sizeof m->data);
            if (m->used <= 0) return 0;
        }
        c = m->data[m->at++];
        if (c == '\n') break;
        if (n < 54) text[n++] = c;
    }
    text[n] = 0;
    if (!strncmp(text,".SH ",4)) { memmove(text,text+4,n-3); return 2; }
    if (!strncmp(text,".B ",3)) memmove(text,text+3,n-2);
    else if (*text == '.') *text = 0;
    return 1;
}

/* The file is only a few KiB. Rescan for backwards moves, keep no index. */
void manual(void) {
    Manual m;
    char text[55], query[32] = "";
    int start = 0, seek = 0, hit = -1, k, row, n;
    m.fd = open("/lib/man1/ep.1",O_RDONLY);
    if (m.fd < 0) { message = "Install /lib/man1/ep.1 or use man ep."; return; }
    for (;;) {
        int found = 0;
        if (lseek(m.fd,0,SEEK_SET) < 0) break;
        m.at = m.used = 0;
        dialog_title(3,"Electric Platen Manual");
        for (row=0; row<start; ++row) if (!manual_line(&m,text)) break;
        for (n=0; n<11; ) {
            int kind = manual_line(&m,text);
            if (!kind) break;
            if (seek) {
                char *s = text;
                while (*s && strncasecmp(s,query,strlen(query))) ++s;
                if (!*s) { ++row; continue; }
                hit = start = row;
                seek = 0;
            }
            overlay(4+n++,text,NULL,kind == 2 || row == hit);
            ++row;
        }
        if (seek) { seek = 0; start = 0; hit = -1; found = -1; }
        else if (n == 11) found = manual_line(&m,text);
        while (n < 11) overlay(4+n++,"",NULL,0);
        dialog_end(15,found < 0 ? "No more matches.  Home  Start    Esc  Close" :
                  "PgUp/Dn  Page    Home  Start    /  Search    F3  Next    Esc  Close");
        k = mouse_key();
        if (k < 0 || k == 27 || k == 13 || k == 10 || k == CLICK) break;
        if (k == HOME) { start = 0; hit = -1; }
        if (k == PRIOR || k == UP) { start -= k == UP ? 1 : 11; if (start < 0) start = 0; }
        if ((k == NEXT || k == DOWN) && found > 0) start += k == DOWN ? 1 : 11;
        if (k == '/' || k == CTRL('F')) {
            if (!prompt("Search manual",query,sizeof query)) continue;
            hit = -1;
            k = FIND_NEXT;
        }
        if (k == FIND_NEXT && *query) { start = hit+1; seek = 1; }
    }
    close(m.fd);
}
