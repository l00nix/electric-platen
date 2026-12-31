/* Keyboard and mouse forms shared by text and both graphics modes. Values are
   applied through the upstream editor in one undo step per dialog. */
#include "commands.h"
#include "properties.h"
#include "view_settings.h"
#include <string.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <stdlib.h>
#include <unistd.h>
#include "screen_cga.h"
#include "palette.h"

enum { INTEGER, INCHES, POINTS, HALF_POINTS, FACE, CHOICE, VERTICAL = 70, HORIZONTAL = 80, FRAME_SIZE = 90 };
typedef struct {
    char label[25];
    unsigned char prop, kind;
    const char *choices;
} Field;

static const char yes_no[] = "No|Yes";
static const Field __far letters[] = {
    {"Font",FONT_NUMBER,FACE,"Courier|Helvetica|Times"},
    {"Size (pt)",SIZE_HALF_POINTS,HALF_POINTS,NULL},
    {"Strikeout",STRIKE,CHOICE,yes_no},
    {"All capitals",CAPITALS,CHOICE,yes_no},
    {"Small capitals",SMALL_CAPITALS,CHOICE,yes_no},
    {"Double underline",DOUBLE_UNDERLINE,CHOICE,yes_no},
    {"Raised (+/- pt)",RAISED_HALF_POINTS,HALF_POINTS,NULL},
    {"Hidden",HIDDEN,CHOICE,yes_no},
    {"",0,0,NULL}
};
static const Field __far paragraphs[] = {
    {"Left indent (in)",INDENT_LEFT,INCHES,NULL},
    {"Right indent (in)",INDENT_RIGHT,INCHES,NULL},
    {"First line (+/- in)",INDENT_FIRST,INCHES,NULL},
    {"Line spacing (pt)",LINE_SPACING,POINTS,NULL},
    {"Space before (pt)",SPACE_BEFORE,POINTS,NULL},
    {"Space after (pt)",SPACE_AFTER,POINTS,NULL},
    {"Keep together",KEEP_TOGETHER,CHOICE,yes_no},
    {"Keep with next",KEEP_WITH_NEXT,CHOICE,yes_no},
    {"",0,0,NULL}
};
static const Field __far margins[] = {
    {"Left (in)",MARGIN_LEFT,INCHES,NULL},{"Right (in)",MARGIN_RIGHT,INCHES,NULL},
    {"Top (in)",MARGIN_TOP,INCHES,NULL},{"Bottom (in)",MARGIN_BOTTOM,INCHES,NULL},
    {"Gutter (in)",MARGIN_GUTTER,INCHES,NULL},
    {"Paper width (in)",PAGE_WIDTH,INCHES,NULL},{"Paper height (in)",PAGE_HEIGHT,INCHES,NULL},
    {"Mirror margins",MARGIN_MIRROR,CHOICE,yes_no},
    {"",0,0,NULL}
};
static const Field __far columns[] = {
    {"Columns (1-16)",SECTION_COLUMNS,INTEGER,NULL},
    {"Space between (in)",SECTION_GAP,INCHES,NULL},
    {"Section start",SECTION_START,CHOICE,"Same page|New column|New page|Odd page|Even page"},
    {"Number lines",SECTION_LINE_NUMBERS,CHOICE,yes_no},
    {"Restart",SECTION_LINE_RESTART,CHOICE,"Each page|Each section|Continue"},
    {"Count by",SECTION_LINE_INTERVAL,INTEGER,NULL},
    {"Line distance (in)",SECTION_LINE_DISTANCE,INCHES,NULL},
    {"Footnotes",SECTION_END_NOTES,CHOICE,"Foot of page|End of section"},
    {"",0,0,NULL}
};
static const Field __far numbers[] = {
    {"Position",NUMBER_PLACE,CHOICE,"None|Top|Bottom"},
    {"Align",NUMBER_ALIGNMENT,CHOICE,"From left edge|Right|Center|Left"},
    {"From edge (in)",NUMBER_DISTANCE,INCHES,NULL},
    {"From left (in)",NUMBER_LEFT,INCHES,NULL},
    {"Start (65535 continues)",NUMBER_START,INTEGER,NULL},
    {"Number style",NUMBER_STYLE,CHOICE,"1 2 3|I II III|i ii iii|A B C|a b c"},
    {"",0,0,NULL}
};
static const Field __far headers[] = {
    {"Paragraph type",HEADER_KIND,CHOICE,"Body|Header|Footer"},
    {"First page",HEADER_FIRST,CHOICE,yes_no},{"Odd pages",HEADER_ODD,CHOICE,yes_no},
    {"Even pages",HEADER_EVEN,CHOICE,yes_no},{"Distance (in)",HEADER_DISTANCE,INCHES,NULL},
    {"Align at",HEADER_FROM_EDGE,CHOICE,"Left margin|Paper edge"},
    {"",0,0,NULL}
};
static const Field __far frame[] = {
    {"Horizontal",POSITION_ACROSS,HORIZONTAL,"Left|Center|Right|Inside|Outside"},
    {"Relative to",POSITION_ACROSS_FROM,CHOICE,"Column|Margins|Page"},
    {"Vertical",POSITION_DOWN,VERTICAL,"In line|Top|Center|Bottom"},
    {"Relative to",POSITION_DOWN_FROM,CHOICE,"Margins|Page"},
    {"Width",POSITION_WIDTH,FRAME_SIZE,"One column|Two columns|Between margins|Picture width"},
    {"Text distance (in)",POSITION_DISTANCE,INCHES,NULL},
    {"",0,0,NULL}
};
static const Field __far borders[] = {
    {"Border",BORDER_TYPE,CHOICE,"None|Box|Sides"},
    {"Style",BORDER_STYLE,CHOICE,"Single|Bold|Double|Solid"},
    {"Left",BORDER_LEFT,CHOICE,yes_no},{"Right",BORDER_RIGHT,CHOICE,yes_no},
    {"Above",BORDER_ABOVE,CHOICE,yes_no},{"Below",BORDER_BELOW,CHOICE,yes_no},
    {"Shading (%)",BORDER_SHADING,INTEGER,NULL},
    {"",0,0,NULL}
};
static const Field __far tabs[] = {
    {"Position (in)",TAB_PLACE,INCHES,NULL},
    {"Action",TAB_ACTION,CHOICE,"Set|Clear|Clear all"},
    {"Alignment",TAB_KIND,CHOICE,"Left|Center|Right|Decimal"},
    {"Leader",TAB_LEADER,CHOICE,"None|Dots|Dashes|Line"},
    {"",0,0,NULL}
};
static const Field __far finding[] = {
    {"Match case",0,CHOICE,yes_no},
    {"Whole words",1,CHOICE,yes_no},
    {"Direction",2,CHOICE,"Forward|Backward"},
    {"",0,0,NULL}
};
static const Field __far viewing[] = {
    {"Show spaces",0,CHOICE,yes_no},
    {"Show tabs",1,CHOICE,yes_no},
    {"Paragraph marks",2,CHOICE,yes_no},
    {"PDF line breaks",3,CHOICE,yes_no},
    {"Show hidden text",4,CHOICE,yes_no},
    {"Text colors",5,CHOICE,SCHEME_NAMES},
    {"Start in Layout",6,CHOICE,yes_no},
    {"Save choices now",7,CHOICE,yes_no},
    {"",0,0,NULL}
};
static const char numbering[] = "None|Right edge|Right, dotted|After a comma";
static const char places[] = "At cursor|At end";
static const Field __far index_fields[] = {
    {"Page numbers",0,CHOICE,numbering+5},
    {"Indent per level (in)",1,INCHES,NULL},
    {"Capitalize main entries",2,CHOICE,yes_no},
    {"Place",3,CHOICE,places},
    {"",0,0,NULL}
};
static const Field __far contents_fields[] = {
    {"Page numbers",0,CHOICE,numbering},
    {"Indent per level (in)",1,INCHES,NULL},
    {"Place",3,CHOICE,places},
    {"",0,0,NULL}
};
static const Field __far *const forms[] = {
    letters,paragraphs,tabs,borders,headers,frame,margins,columns,numbers,finding,viewing,index_fields,contents_fields
};
static const char *const titles[] = {"Font","Paragraph","Tab stops","Borders","Header or footer",
                                     "Position (arrows or inches)","Margins and paper","Section and columns","Page numbers","Search options","Preferences","Index","Table of contents"};

/* Font numbers are the three families in the upstream PDF description. */
static int choice_index(const Field __far *f, long value) {
    if (value == SECTION_MIXED) return -1;
    if (f->kind >= VERTICAL) return value >= 0 ? -1 : -f->kind-(int)value;
    return f->kind == FACE ? value < 8 ? 0 : value < 16 ? 1 : 2 : (int)value;
}

/* Turn a Word value into an editable caption. All fields fit in 18 cells. */
static void render(char *text, const Field __far *f, long value) {
    *text = 0;
    if (value == SECTION_MIXED) return;
    if (f->kind >= VERTICAL && value >= 0) inches_write(text,(int)value);
    else if (f->choices) {
        int n = choice_index(f,value);
        const char *s = f->choices;
        while (n-- > 0) {
            s = strchr(s,'|');
            if (!s) return;
            ++s;
        }
        while (*s && *s != '|') *text++ = *s++;
        *text = 0;
    } else if (f->kind == INTEGER) decimal(text,value);
    else if (value < -31680 || value > 31680) return;
    else if (f->kind == INCHES) inches_write(text,(int)value);
    else if (f->kind == HALF_POINTS) points_write(text,(int)value*10);
    else if (value == SPACING_AUTO && f->prop == LINE_SPACING) strcpy(text,"auto");
    else points_write(text,(int)value);
}

/* Parse each unit only once, on leaving its field. A blank preserves mixed values. */
static int parse(const Field __far *f, const char *text, long *value) {
    long n = 0;
    int t;
    if (!*text) { *value = SECTION_MIXED; return 1; }
    if (f->kind == INTEGER) {
        while (*text) {
            if (*text < '0' || *text > '9') return 0;
            n = n*10 + *text++ - '0';
            if (n > 65535L) return 0;
        }
    } else if (f->kind == POINTS && f->prop == LINE_SPACING && !strcmp(text,"auto")) n = SPACING_AUTO;
    else {
        if (!measurement_read(text,(f->kind == INCHES || f->kind >= VERTICAL) ? "in" : "pt",&t)) return 0;
        if (f->kind == HALF_POINTS && t%10) return 0;
        n = f->kind == HALF_POINTS ? t/10 : t;
    }
    *value = n;
    return 1;
}

/* Cycle a short list of choices, wrapping at both ends. */
static long cycle(const Field __far *f, long old, int back) {
    int n = 1, index = choice_index(f,old);
    const char *s;
    for (s = f->choices; *s; ++s) if (*s == '|') ++n;
    index = index < 0 ? 0 : (index + (back ? n-1 : 1)) % n;
    if (f->kind >= VERTICAL) return -f->kind-index;
    return f->kind == FACE ? index * 8 : index;
}

/* Show only the active dialog. Moving away validates the current field.
   Nothing reaches the document until Enter is pressed. */
static int form(int k, long *values, int omit_last) {
    const Field __far *fields = forms[k-FONT];
    const char *hint = "Tab Move  Arrows Choose   [Enter OK] [Esc Back]";
    int count = 0, active = 0, start, i;
    while (fields[count].label[0]) ++count;
    count -= omit_last;
    start = 4 + (8-count)/2;
    for (;;) {
        char text[19];
        const Field __far *f = fields + active;
        long *v = values + f->prop;
        int c;
        overlay(start, titles[k-FONT], NULL, 1);
        for (i = 0; i < count; ++i) {
            char caption[25];
            int j;
            for (j=0; j<24 && fields[i].label[j]; ++j) caption[j] = fields[i].label[j];
            caption[j] = 0;
            render(text,fields+i,values[fields[i].prop]);
            overlay(start+1+i,caption,text,i == active);
        }
        overlay(start+count+1, hint, NULL, 1);
        if (f->choices && f->kind < VERTICAL) {
            c = mouse_key();
            if (c == LEFT || c == RIGHT || c == ' ') {
                *v = cycle(f,*v,c == LEFT);
                continue;
            }
        } else {
            char before[19];
            render(text,f,*v);
            strcpy(before,text);
            c = field_input(start+1+active,42,18,text,sizeof text,f->choices ? 4 : 1);
            if (!c) return 0;
            if (f->choices && (c == LEFT || c == RIGHT || c == ' ')) {
                *v = cycle(f,*v,c == LEFT);
                continue;
            }
            if ((strcmp(before,text) && !parse(f,text,v)) ||
                ((k == INDEX_OPTIONS || k == CONTENTS_OPTIONS) && (*v < 0 || *v > 2880)) ||
                (*v != SECTION_MIXED &&
                ((k == FONT && !letter_property_allowed(f->prop,(int)*v)) ||
                 (k == PARAGRAPH && !paragraph_property_allowed(f->prop,(int)*v)) ||
                 (k == FRAME && !position_allowed(f->prop,(int)*v)) ||
                 (k == BORDER && *v > 100) || (k == COLUMNS && f->prop == SECTION_COLUMNS &&
                    (*v < 1 || *v > 16))))) {
                hint = "Invalid value.   Enter a new value or Esc";
                continue;
            }
        }
        if (c == CLICK && mouse_x >= 14 && mouse_x < 65) {
            int row = mouse_y-start-1;
            if (row == count && mouse_x >= 42) return mouse_x < 53;
            if (row >= 0 && row < count) {
                active = row;
                f = fields + active;
                if (f->choices && mouse_x >= 41)
                    values[f->prop] = cycle(f,values[f->prop],0);
            }
            continue;
        }
        if (c == 27 || c < 0) return 0;
        if ((c == 1 && (!f->choices || f->kind >= VERTICAL)) || c == 10 || c == 13) return 1;
        if (c == BACK_TAB) c = UP;
        if (c == 9 || c == DOWN || c == UP) active = (active+(c == UP ? count-1 : 1))%count;
    }
}

/* Keep unedited properties intact, especially those inherited from styles. */
int settings(int k) {
    long old[MOST_PROPERTIES], values[MOST_PROPERTIES];
    FormatChange change;
    int *v = change.values, group = k == MARGINS ? MARGIN_SETTINGS :
                                  k == COLUMNS ? SECTION_SETTINGS : NUMBER_SETTINGS;
    uint32_t a = begin(), b = finish();
    int i, modified = 0;
    int kind = k == FRAME ? CHANGE_POSITION : k == HEADER ? CHANGE_HEADER :
               k == TABS ? CHANGE_TAB : CHANGE_BORDERS;
    if (ed.document.text_form) { message = "Formatting needs a Word for DOS .doc file."; return EDIT_NOTHING; }
    for (i = 0; i < MOST_PROPERTIES; ++i) { v[i] = MIXED; old[i] = SECTION_MIXED; }
    if (k == RULER) {
        change.kind = CHANGE_TAB;
        if (!ruler_tab(v)) return EDIT_NOTHING;
        return edit_change_paragraphs(&ed,pos,a,b,&change,1);
    }
    if (k >= MARGINS) edit_section_values(&ed,a,b,group,old);
    else {
        if (k == FONT) edit_letter_values(&ed,a,b,v);
        if (k == PARAGRAPH) edit_paragraph_values(&ed,a,b,v);
        if (k == BORDER || k == HEADER || k == FRAME) edit_extra_values(&ed,a,b,kind,v);
        if (k == HEADER && !v[HEADER_KIND]) v[HEADER_FIRST] = v[HEADER_ODD] = v[HEADER_EVEN] = 1;
        if (k == TABS) { v[TAB_ACTION] = TAB_SET; v[TAB_PLACE] = 720; v[TAB_KIND] = v[TAB_LEADER] = 0; }
        for (i = 0; i < MOST_PROPERTIES; ++i) if (v[i] != MIXED) old[i] = v[i];
    }
    memcpy(values,old,sizeof old);
    if (!form(k,values,0)) return EDIT_NOTHING;
    for (i = 0; i < MOST_PROPERTIES; ++i) {
        if (k != TABS && values[i] == old[i]) values[i] = SECTION_MIXED;
        if (values[i] != SECTION_MIXED) modified = 1;
        v[i] = values[i] == SECTION_MIXED ? MIXED : (int)values[i];
    }
    if (!modified) return EDIT_NOTHING;
    if (k >= MARGINS) return edit_format_sections(&ed,pos,a,b,group,values);
    if (k == FONT) return edit_format_letters(&ed,pos,a,b,v);
    if (k == PARAGRAPH) return edit_format_paragraphs(&ed,pos,a,b,v);
    if (k == HEADER) return edit_header_footer(&ed,pos,a,b,v);
    change.kind = kind;
    return edit_change_paragraphs(&ed,pos,a,b,&change,1);
}

unsigned char scheme;

/* Convert an editor cell into one of the PC color pairs from the host. */
int scheme_ink(int color) {
    int part = 0, pair;
    if (color >= HOT) {
        static const unsigned char special[] = {0x74,0x1f,0x70,0x4f,0x70};
        return special[color-HOT];
    }
    if (!scheme && color == SELECTED) return 0x70;
    if (color >= BAR) part = color - BAR + 6;
    else if (color && color != SELECTED) {
        if (scheme && (color & (color-1))) part = 10;
        else if (color & DOUBLE_LINE) part = 5;
        else if (color & UNDER) part = 3;
        else if (color & EMPHASIS) part = 2;
        else if (color & STRIKETHROUGH) part = 4;
        else part = 1;
    }
    pair = schemes[scheme][part];
    return color == SELECTED ? ((pair & 7) << 4) | (pair >> 4) : pair;
}

/* One optional, fixed-length file in HOME. Only replace our own record.
   The signature and all fields must match before any setting is used. */
static int view_file(int save) {
    char path[PATH_CAP], *home = getenv("HOME");
    unsigned char record[11] = "EPV1", before[12];
    int fd, i, ok;
    struct stat st;
    if (!home || !*home || strlen(home)+12 >= sizeof path) return 0;
    strcpy(path,home);
    strcat(path,"/epview.cfg");
    if (save) sync();
    if (!lstat(path,&st)) {
        if (!S_ISREG(st.st_mode)) return 0;
        fd = open(path,save ? O_RDWR : O_RDONLY);
        if (fd < 0) return 0;
        if (read(fd,before,sizeof before) != sizeof record || memcmp(before,record,4)) {
            close(fd);
            return 0;
        }
        for (i=4; i<11; ++i) {
            if (before[i] >= (i==9 ? sizeof schemes / sizeof *schemes : 2)) {
                close(fd);
                return 0;
            }
        }
        if (!save) {
            close(fd);
            view_settings.spaces = before[4];
            view_settings.tabs = before[5];
            view_settings.paragraph_marks = before[6];
            view_settings.printed_breaks = before[7];
            view_settings.hidden_text = before[8];
            scheme = before[9];
            view_settings.layout = before[10];
            return 1;
        }
        if (lseek(fd,0,SEEK_SET) != 0) { close(fd); return 0; }
    } else {
        if (!save) return 0;
        fd = open(path,O_CREAT|O_EXCL|O_WRONLY,0600);
        if (fd < 0) return 0;
    }
    record[4] = view_settings.spaces;
    record[5] = view_settings.tabs;
    record[6] = view_settings.paragraph_marks;
    record[7] = view_settings.printed_breaks;
    record[8] = view_settings.hidden_text;
    record[9] = scheme;
    record[10] = view_settings.layout;
    ok = write(fd,record,sizeof record) == sizeof record;
    return close(fd) == 0 && ok;
}

/* Batch printing and list generation never depend on screen settings. */
void load_view(void) {
    view_settings.hidden_text = 1;
    view_file(0);
}

/* Search direction and screen marks are session preferences, outside
   the undo history. They never change bytes stored in the document. */
void options(int k) {
    long values[8];
    if (k == SEARCH_OPTIONS) {
        values[0] = match_case;
        values[1] = whole_word;
        values[2] = backwards;
        if (!form(k,values,0)) return;
        match_case = values[0];
        whole_word = values[1];
        backwards = values[2];
    } else {
        values[0] = view_settings.spaces;
        values[1] = view_settings.tabs;
        values[2] = view_settings.paragraph_marks;
        values[3] = view_settings.printed_breaks;
        values[4] = view_settings.hidden_text;
        values[5] = scheme;
        values[6] = view_settings.layout;
        values[7] = 0;
        if (!form(k,values,0)) return;
        view_settings.spaces = values[0];
        view_settings.tabs = values[1];
        view_settings.paragraph_marks = values[2];
        view_settings.printed_breaks = values[3];
        view_settings.hidden_text = values[4];
        scheme = values[5];
        view_settings.layout = values[6];
        if (values[7]) message = view_file(1) ? "Saved preferences." : "Cannot save preferences in HOME.";
    }
}

/* Existing lists refresh in place. An index must include page numbers. */
int list_options(int index, ListLook *look) {
    long values[4];
    int update;
    if (!marked_entries(&ed,index ? LIST_INDEX : LIST_CONTENTS,&update)) {
        message = "No matching entries. Use Insert to mark them first.";
        return 0;
    }
    values[0] = look->numbers - index;
    values[1] = look->indent;
    values[2] = look->capitals;
    values[3] = index;
    if (!form(index ? INDEX_OPTIONS : CONTENTS_OPTIONS,values,update)) return 0;
    look->numbers = values[0] + index;
    look->indent = values[1];
    look->capitals = values[2];
    look->at_end = update || values[3];
    return 1;
}
