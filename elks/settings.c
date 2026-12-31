/* Share the real-mode far segment with the other dialogs and preview. */
#pragma code_seg("EP_FORMS", "FAR_DATA")
/* Keyboard and mouse forms shared by text and both graphics modes. Values are
   applied through the upstream editor in one undo step per dialog. */
#include "commands.h"
#include "insert.h"
#include "properties.h"
#include "view_settings.h"
#include <string.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <stdlib.h>
#include <unistd.h>
#include "screen_cga.h"
#include "palette.h"
#include "picture_file.h"
#include "memory.h"
#include "formats.h"

enum { INTEGER, INCHES, POINTS, HALF_POINTS, FACE, CHOICE, VERTICAL = 70, HORIZONTAL = 80, FRAME_SIZE = 90 };
typedef struct {
    const char *label;
    unsigned char prop, kind;
    const char *choices;
} Field;

static const char yes_no[] = "No|Yes";
static const char colors[] = "Black|Red|Green|Blue|Violet|Magenta|Yellow|White";
static const Field __far letters[] = {
    {"Bold",BOLD,CHOICE,yes_no},{"Italic",ITALIC,CHOICE,yes_no},
    {"Underline",UNDERLINE,CHOICE,yes_no},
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
    {"Alignment",ALIGNMENT,CHOICE,"Left|Center|Right|Justified"},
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
    {"Even pages",HEADER_EVEN,CHOICE,yes_no},
    {"Align at",HEADER_FROM_EDGE,CHOICE,"Left margin|Paper edge"},
    {"Distance (in)",HEADER_DISTANCE,INCHES,NULL},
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
    {"Line color",BORDER_COLOR,CHOICE,colors},
    {"Shading (%)",BORDER_SHADING,INTEGER,NULL},
    {"Shading color",SHADING_COLOR,CHOICE,colors},
    {"",0,0,NULL}
};
static const Field __far tabs[] = {
    {"Position (in)",TAB_PLACE,INCHES,NULL},
    {"Action",TAB_ACTION,CHOICE,"Set|Clear|Clear all"},
    {"Alignment",TAB_KIND,CHOICE,"Left|Center|Right|Decimal"},
    {"Leader",TAB_LEADER,CHOICE,"None|Dots|Dashes|Line"},
    {"Move from (in)",TAB_BEFORE,INCHES,NULL},
    {"Stage another",TAB_VALUES,CHOICE,yes_no},
    {"",0,0,NULL}
};
static const Field __far pictures[] = {
    {"Width (in)",0,INCHES,NULL},
    {"Height (in)",1,INCHES,NULL},
    {"Kind of picture",2,CHOICE,"Capture|PCX|TIFF|Lotus PIC|HPGL|Postscript|print file"},
    {"Keep proportions",3,CHOICE,yes_no},
    {"",0,0,NULL}
};
static const Field __far running[] = {
    {"Header from top (in)",0,INCHES,NULL},
    {"Footer from bottom (in)",1,INCHES,NULL},
    {"",0,0,NULL}
};
static const Field __far finding[] = {
    {"Match case",0,CHOICE,yes_no},
    {"Whole words",1,CHOICE,yes_no},
    {"Direction",2,CHOICE,"Forward|Backward"},
    {"",0,0,NULL}
};
static const Field __far printing[] = {
    {"Printer fonts",0,CHOICE,"PDF|TTY"},
    {"Printed line breaks",1,CHOICE,yes_no},
    {"Save choices now",2,CHOICE,yes_no},
    {"",0,0,NULL}
};
static const Field __far viewing[] = {
    {"Show spaces",0,CHOICE,yes_no},
    {"Show tabs",1,CHOICE,yes_no},
    {"Paragraph marks",2,CHOICE,yes_no},
    {"Printed line breaks",3,CHOICE,yes_no},
    {"Show hidden text",4,CHOICE,yes_no},
    {"Text colors",5,CHOICE,SCHEME_NAMES},
    {"Start in Layout",6,CHOICE,yes_no},
    {"Ribbon",8,CHOICE,yes_no},{"Status bar",9,CHOICE,yes_no},
    {"Vertical scroll",10,CHOICE,yes_no},{"Horizontal scroll",11,CHOICE,yes_no},
    {"Show line numbers",12,CHOICE,yes_no},
    {"Save choices now",7,CHOICE,yes_no},
    {"Edit text colors",13,CHOICE,yes_no},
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
    letters,paragraphs,tabs,borders,headers,frame,margins,columns,numbers,finding,viewing,index_fields,contents_fields,pictures,running
};
static const char *const titles[] = {"Format Character","Format Paragraph","Format Tabs","Format Borders","Header or footer",
                                     "Position (arrows or inches)","Margins and paper","Section and columns","Page numbers","Search options","Preferences","Index","Table of contents","Insert Picture","Running positions"};

/* Both upstream printer descriptions fit inside the program. A fallback
   width for a stored code does not make it a named font. */
unsigned char tty_fonts;
const char *font_label(int font, char *text) {
    if (!font) return tty_fonts ? "Fixed 10 cpi" : "Courier";
    if (!tty_fonts && font == 8) return "Helvetica";
    if (!tty_fonts && font == 16) return "Times";
    strcpy(text,"Unknown ");
    decimal(text+8,font);
    return text;
}

/* Printer aliases keep their original code until a new font is selected. */
static int choice_index(const Field __far *f, long value) {
    if (value == SECTION_MIXED) return -1;
    if (f->kind >= VERTICAL) return value >= 0 ? -1 : -f->kind-(int)value;
    return f->kind == FACE ? value < 8 ? 0 : value < 16 ? 1 : 2 : (int)value;
}

/* Turn a Word value into an editable caption. All fields fit in 18 cells. */
static void render(char *text, const Field __far *f, long value) {
    *text = 0;
    if (value == SECTION_MIXED) return;
    if (f->kind == FACE) {
        const char *name = font_label((int)value,text);
        if (name != text) strcpy(text,name);
    } else if (f->kind >= VERTICAL && value >= 0) inches_write(text,(int)value);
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
    if (f->kind == FACE && tty_fonts) return 0;
    for (s = f->choices; *s; ++s) if (*s == '|') ++n;
    index = index < 0 ? 0 : (index + (back ? n-1 : 1)) % n;
    if (f->kind >= VERTICAL) return -f->kind-index;
    return f->kind == FACE ? index * 8 : index;
}

/* Mixed checkboxes cycle through On, Off and unchanged. Remember
   the starting state, including the other half of a capitals pair. */
static void choose(const Field __far *f, long *values, int k, unsigned mixed, int back) {
    int prop = f->prop;
    long value = values[prop];
    if (f->choices != yes_no) { values[prop] = cycle(f,value,back); return; }
    if (value == SECTION_MIXED) value = !back;
    else if ((mixed & (1u << prop)) && value == back) value = SECTION_MIXED;
    else value = !value;
    values[prop] = value;
    if (k == FONT && (prop == CAPITALS || prop == SMALL_CAPITALS)) {
        int other = prop == CAPITALS ? SMALL_CAPITALS : CAPITALS;
        if (value == 1) values[other] = 0;
        if (value == SECTION_MIXED && (mixed & (1u << other))) values[other] = SECTION_MIXED;
    }
}

/* The largest product is 31680 twips times 100000 pixels.
   Use unsigned arithmetic even on machines with 16-bit ints. */
static long scaled(long side, long across, long down) {
    unsigned long value = ((unsigned long)side * down + across/2) / across;
    return value > 31680 ? 31681 : value ? value : 1;
}

/* Show only the active dialog. Moving away validates the current field.
   Nothing reaches the document until Enter is pressed. */
static int fields_box(int k, long *values, int omit_last, const char *note, const PictureFile *pic) {
    const Field __far *fields = k == PRINTER_SETUP ? printing : forms[k-FONT];
    const char *hint = "Tab Next  Arrows Choose  Space Change  Enter OK  Esc Cancel";
    int count = 0, active = 0, start, i, keep = pic && values[3];
    unsigned mixed = 0;
    while (fields[count].label[0]) {
        int prop = fields[count].prop;
        if (fields[count].choices == yes_no && values[prop] == SECTION_MIXED) mixed |= 1u << prop;
        ++count;
    }
    count -= omit_last;
    start = 1 + (14-count)/2;
    for (;;) {
        char text[19];
        const Field __far *f = fields + active;
        long *v = values + f->prop;
        int c;
        if (pic) {
            if (!keep && values[3]) values[1] = scaled(values[0],pic->across,pic->down);
            keep = values[3];
        }
        dialog_title(start,k == PRINTER_SETUP ? "Printer Setup" : titles[k-FONT]);
        overlay(start+1,note ? note : "",NULL,0);
        for (i = 0; i < count; ++i) {
            render(text,fields+i,values[fields[i].prop]);
            dialog_field(start+2+i,fields[i].label,text,i == active,
                         fields[i].choices == yes_no ? 2 : fields[i].choices != NULL);
        }
        overlay(start+count+2,"",NULL,0);
        dialog_end(start+count+3,hint);
        if (f->choices && f->kind < VERTICAL) {
            c = mouse_key();
            if (c == LEFT || c == RIGHT || c == ' ') {
                choose(f,values,k,mixed,c == LEFT);
                continue;
            }
        } else {
            char before[19];
            render(text,f,*v);
            strcpy(before,text);
            c = field_input(start+2+active,42,18,text,sizeof text,f->choices ? 4 : 1);
            if (!c) return 0;
            if (f->choices && (c == LEFT || c == RIGHT || c == ' ')) {
                choose(f,values,k,mixed,c == LEFT);
                continue;
            }
            if ((strcmp(before,text) && !parse(f,text,v)) ||
                (pic && *v <= 0) ||
                ((k == INDEX_OPTIONS || k == CONTENTS_OPTIONS) && (*v < 0 || *v > 2880)) ||
                (*v != SECTION_MIXED &&
                ((k == FONT && !letter_property_allowed(f->prop,(int)*v)) ||
                 (k == PARAGRAPH && !paragraph_property_allowed(f->prop,(int)*v)) ||
                 (k == FRAME && !position_allowed(f->prop,(int)*v)) ||
                 (k == BORDER && *v > 100) || (k == COLUMNS && f->prop == SECTION_COLUMNS &&
                    (*v < 1 || *v > 16))))) {
                hint = "Invalid value. Retry or Esc";
                continue;
            }
            if (pic && pic->across && values[3] && strcmp(before,text)) {
                values[1-active] = active ? scaled(*v,pic->down,pic->across) :
                                           scaled(*v,pic->across,pic->down);
            }
        }
        if (c == CLICK && mouse_x >= 14 && mouse_x < 65) {
            int row = mouse_y-start-2;
            if (row == count+1 && mouse_x >= 42) return mouse_x < 52;
            if (row >= 0 && row < count) {
                active = row;
                f = fields + active;
                if (f->choices && (mouse_x >= 41 || f->choices == yes_no))
                    choose(f,values,k,mixed,0);
            }
            continue;
        }
        if (c == 27 || c < 0) return 0;
        if ((c == 1 && (!f->choices || f->kind >= VERTICAL)) || c == 10 || c == 13) return 1;
        if (c == BACK_TAB) c = UP;
        if (c == 9 || c == DOWN || c == UP) active = (active+(c == UP ? count-1 : 1))%count;
    }
}

/* Most dialogs have no additional status or linked dimensions. */
static int form(int k, long *values, int omit_last) {
    return fields_box(k,values,omit_last,NULL,NULL);
}

/* Fit to this column and an eight-inch height, as on DOS. Unrecognized
   files require an explicit choice of Word link type. */
int picture_options(const char *name, const char *file) {
    PictureFile pic;
    TextLine line;
    long v[4];
    int n;
    if (!picture_read(&pic,file)) {
        message = "Cannot read this picture.";
        return EDIT_NOTHING;
    }
    line = line_from(&layout,line_containing(&layout,pos));
    v[0] = (line.right_edge-line.left_edge)*144L;
    if (v[0] < 144) v[0] = 144;
    if (v[0] > 31680) v[0] = 31680;
    v[3] = pic.across != 0;
    v[1] = v[3] ? scaled(v[0],pic.across,pic.down) : v[0];
    if (v[1] > 11520) {
        v[1] = 11520;
        v[0] = v[3] ? scaled(v[1],pic.down,pic.across) : v[1];
    }
    for (n=0; picture_kinds[n] && pic.kind != picture_kinds[n]; ++n) {}
    v[2] = picture_kinds[n] ? n : SECTION_MIXED;
    if (!fields_box(PICTURE,v,!v[3],name,&pic)) return EDIT_NOTHING;
    if (v[2] == SECTION_MIXED || v[0] > 31680 || v[1] > 31680) {
        message = "Check picture kind and size.";
        return EDIT_NOTHING;
    }
    return insert_picture(&ed,&pos,begin(),finish(),name,picture_kinds[(int)v[2]],v[0],v[1],&message);
}

/* Preview the selected paragraphs' stops. Allocate one change at a
   time, then submit the whole list as a single undoable edit. */
static int tab_dialog(uint32_t a, uint32_t b, uint8_t *bytes, int length) {
    FormatChange *list = NULL;
    int count = 0, result = EDIT_NOTHING;
    for (;;) {
        FormatChange *next;
        TabStop stops[MOST_TAB_STOPS];
        char note[54];
        long v[TAB_VALUES+1] = {TAB_SET,720,SECTION_MIXED,0,0,0};
        int i, n = bytes ? tab_stops(bytes,length,stops) : edit_tab_stops(&ed,a,b,list,count,stops,MOST_TAB_STOPS);
        if (n < 0) { result = n; break; }
        strcpy(note,"Stops:");
        for (i=0; i<n && strlen(note)<40; ++i) {
            strcat(note," ");
            inches_write(note+strlen(note),stops[i].place);
        }
        if (i<n) strcat(note," ...");
        if (!fields_box(TABS,v,0,note,NULL)) break;
        if (v[TAB_ACTION] == TAB_CLEAR_ALL) count = 0;
        next = memory_resize(list,(count+1)*sizeof *list);
        if (!next) { result = EDIT_NO_ROOM; break; }
        list = next;
        next += count++;
        next->kind = CHANGE_TAB;
        for (i=0; i<MOST_PROPERTIES; ++i)
            next->values[i] = i < TAB_VALUES && v[i] != SECTION_MIXED ? (int)v[i] : MIXED;
        if (bytes) {
            length = paragraph_change(bytes,length,next);
            if (length < 0 || !v[TAB_VALUES]) { result = length; break; }
            count = 0;
        } else if (!v[TAB_VALUES]) {
            result = edit_change_paragraphs(&ed,pos,a,b,list,count);
            break;
        }
    }
    memory_free(list);
    return result;
}

/* Keep unedited properties intact, especially those inherited from styles. */
int settings(int k, Style *style) {
    uint8_t bytes[255];
    size_t length = 0;
    int table = k == FONT ? LETTER_FORMATS : k >= MARGINS ? SECTION_FORMATS : PARAGRAPH_FORMATS;
    int result;
    long old[MOST_PROPERTIES], values[MOST_PROPERTIES];
    FormatChange change;
    int *v = change.values, group = k == MARGINS ? MARGIN_SETTINGS :
                                  k == COLUMNS ? SECTION_SETTINGS : NUMBER_SETTINGS;
    uint32_t a = begin(), b = finish();
    int i, modified = 0;
    int kind = k == PARAGRAPH ? CHANGE_VALUES : k == FRAME ? CHANGE_POSITION : k == HEADER ? CHANGE_HEADER :
               CHANGE_BORDERS;
    if (ed.document.text_form) { message = "Formatting needs a Word for DOS .doc file."; return EDIT_NOTHING; }
    for (i = 0; i < MOST_PROPERTIES; ++i) { v[i] = MIXED; old[i] = SECTION_MIXED; }
    if (style) {
        const uint8_t *source = format_bytes(table,k == FONT ? style->letters : style->layout,&length);
        if (length && (source[0]&1)) return EDIT_STYLED;
        if (table == SECTION_FORMATS) section_expand(bytes,source,length);
        else if (length) memcpy(bytes,source,length);
    }
    if (k == TABS) {
        result = tab_dialog(a,b,style ? bytes : NULL,length);
        if (!style || result <= 0) return result;
        length = result;
        goto store;
    }
    if (k == RULER) {
        change.kind = CHANGE_TAB;
        if (!ruler_tab(v)) return EDIT_NOTHING;
        return edit_change_paragraphs(&ed,pos,a,b,&change,1);
    }
    if (style) {
        const Field __far *field = forms[k-FONT];
        if (k == FRAME && paragraph_extra(bytes,length,CHANGE_HEADER,HEADER_KIND)) {
            message = "Change Header/Footer to Body before setting a frame.";
            return PROBLEM_RANGE;
        }
        for (; *field->label; ++field) {
            i = field->prop;
            if (k == RUNNING) old[i] = header_distance(bytes,i);
            else if (k >= MARGINS) old[i] = section_setting(bytes,group,i);
            else if (k == FONT) old[i] = letter_property(bytes,length,i);
            else old[i] = paragraph_extra(bytes,length,kind,i);
        }
    } else if (k >= MARGINS) edit_section_values(&ed,a,b,group,old);
    else {
        if (k == FONT) edit_letter_values(&ed,a,b,v);
        if (k == PARAGRAPH) edit_paragraph_values(&ed,a,b,v);
        if (k == BORDER || k == HEADER || k == FRAME) edit_extra_values(&ed,a,b,kind,v);
        if (k == HEADER && !v[HEADER_KIND]) v[HEADER_FIRST] = v[HEADER_ODD] = v[HEADER_EVEN] = 1;
        for (i = 0; i < MOST_PROPERTIES; ++i) if (v[i] != MIXED) old[i] = v[i];
    }
    memcpy(values,old,sizeof old);
    if (!form(k,values,style && k == HEADER)) return EDIT_NOTHING;
    if (k == FONT && values[UNDERLINE] == 1 && values[DOUBLE_UNDERLINE] == 1) {
        values[old[DOUBLE_UNDERLINE] == 1 ? DOUBLE_UNDERLINE : UNDERLINE] = 0;
    }
    for (i = 0; i < MOST_PROPERTIES; ++i) {
        if (values[i] == old[i]) values[i] = SECTION_MIXED;
        if (values[i] != SECTION_MIXED) modified = 1;
        v[i] = values[i] == SECTION_MIXED ? MIXED : (int)values[i];
    }
    if (!modified) return EDIT_NOTHING;
    change.kind = kind;
    if (style) {
        if (k == RUNNING) {
            long height = section_setting(bytes,MARGIN_SETTINGS,PAGE_HEIGHT);
            for (i=0; i<2; ++i) if (values[i] != SECTION_MIXED) {
                long distance = values[i];
                if (distance < 0 || distance > height) return PROBLEM_RANGE;
                if (i) distance = height-distance;
                bytes[18+2*i] = (uint8_t)distance;
                bytes[19+2*i] = (uint8_t)(distance>>8);
            }
            length = section_shorten(bytes);
        } else if (k >= MARGINS) {
            result = section_change(bytes,group,values);
            if (result < 0) return result;
            length = section_shorten(bytes);
        } else if (k == FONT) length = properties_change(bytes,length,v,1);
        else {
            result = paragraph_change(bytes,length,&change);
            if (result < 0) return result;
            length = result;
        }
    store:
        result = format_number(table,bytes,length);
        if (result < 0) return EDIT_NO_ROOM;
        if (k == FONT) style->letters = result;
        else style->layout = result;
        return EDIT_DONE;
    }
    if (k >= MARGINS) return edit_format_sections(&ed,pos,a,b,group,values);
    if (k == FONT) return edit_format_letters(&ed,pos,a,b,v);
    if (k == PARAGRAPH) return edit_format_paragraphs(&ed,pos,a,b,v);
    if (k == HEADER) return edit_header_footer(&ed,pos,a,b,v);
    return edit_change_paragraphs(&ed,pos,a,b,&change,1);
}

static unsigned char scheme;
enum { PAIRS = 22, BASE_VIEW = 11, SAME_INK = 128 };
static unsigned char custom, pairs[PAIRS];

/* The last nine elements are ELKS controls shared by all presets. */
static unsigned char preset(int base, int part) {
    static const unsigned char controls[] = {0x74,0x1f,0x70,0x4f,0x70,0x00,0x78,0x3f,0x71};
    if (part >= 20) part = 8;
    return part < 11 ? schemes[base][part] : controls[part-11];
}

/* The shadow is intentionally blank. Other cells must stay legible. */
static int invisible(int i, unsigned char pair) {
    return i != 11+SHADOW-HOT && (pair&15) == (pair>>4);
}

/* Preview valid choices in text mode. Restore all prior pairs on Esc. */
static int edit_colors(int base) {
    static const char *const names[] = {
        "Page","Bold","Italic","Underline","Strike","Double underline","Menu","Title","Ruler","Chosen",
        "Combined","Hot key","Ribbon","Button","Close","Track","Shadow","Dimmed","Active","Edge","Page/column break","Section break"
    };
    unsigned char saved[PAIRS], was_custom = custom;
    int i, active = 0, refresh = 1;
    display(); /* Clear the larger Preferences form before opening the palette. */
    memcpy(saved,pairs,sizeof pairs);
    if (!custom || scheme != base)
        for (i=0; i<PAIRS; ++i) pairs[i] = preset(base,i);
    custom = 1;
    for (;;) {
        unsigned char *pair = pairs+active;
        int c, before = *pair, bad = invisible(active,*pair);
        if (refresh && !bad) recolor();
        swatches(active);
        for (i=active/11*11; i<active/11*11+11; ++i) {
            char text[10], *end = decimal(text,pairs[i]&15);
            strcpy(end," / ");
            decimal(end+3,pairs[i]>>4);
            if (pairs[i] == SAME_INK) strcpy(text,"Same");
            overlay(4+i%11,names[i],text,i == active);
        }
        dialog_end(15,bad ? "Same colors. Change a color or R to reset." :
                   before < SAME_INK && (low_contrast[before>>4] & (1u<<(before&15))) ?
                   "Hard to read. R Reset  Enter Save  Esc Cancel" :
                   "Arrows Item/Ink  Space Paper  S Same  R Reset  Enter Save  Esc Cancel");
        c = mouse_key();
        if (c == CLICK && mouse_x >= 30 && mouse_x < 62) {
            int n = (mouse_x-30)/2;
            if (mouse_y == 2) c = 'a'+n;
            if (mouse_y == 3 && n < 8) c = 'A'+n;
        }
        if (c == CLICK && mouse_y == 15 && mouse_x >= 42) c = mouse_x < 52 ? 13 : 27;
        if (c == 27 || c < 0) {
            memcpy(pairs,saved,sizeof pairs);
            custom = was_custom;
            return 0;
        }
        if (c == LEFT || c == RIGHT) *pair = (*pair&112) | ((*pair+(c == LEFT ? 15 : 1))&15);
        else if (c == ' ') *pair = (*pair+16)&127;
        else if (c >= 'a' && c <= 'p') *pair = (*pair&112) + c-'a';
        else if (c >= 'A' && c <= 'H') *pair = (*pair&15) + (c-'A')*16;
        else if ((c|32) == 's' && (active == 1 || active == 3)) *pair = SAME_INK;
        else if ((c|32) == 'r') *pair = preset(base,active);
        else if (!bad) {
            if (c == 13 || c == 10) break;
            if (c == CLICK && mouse_y >= 4 && mouse_y < 15) active = active/11*11+mouse_y-4;
            if (c == UP || c == DOWN || c == 9) active = (active+(c == UP ? PAIRS-1 : 1))%PAIRS;
            if (c == HOME || c == END) active = c == HOME ? 0 : PAIRS-1;
            if (c == PRIOR || c == NEXT) active = (active+11)%PAIRS;
        }
        refresh = before != *pair;
    }
    for (i=0; i<PAIRS; ++i) if (pairs[i] != preset(base,i)) break;
    custom = i != PAIRS;
    return 1;
}

/* Convert an editor cell into one of the PC color pairs from the host. */
int scheme_ink(int color) {
    int part = 0, pair;
    if (color >= SWATCH+16) part = color-SWATCH-16;
    else if (color >= SWATCH) return color-SWATCH + (color == SWATCH || color == SWATCH+1 ? 112 : 0);
    else if (color >= HOT) part = 11+color-HOT;
    else if (!scheme && !custom && color == SELECTED) return 0x70;
    else if (color >= BAR) part = color - BAR + 6;
    else if (color && color != SELECTED) {
        if ((scheme || custom) && (color & (color-1))) part = 10;
        else if (color & DOUBLE_LINE) part = 5;
        else if (color & UNDER) part = 3;
        else if (color & EMPHASIS) part = 2;
        else if (color & STRIKETHROUGH) part = 4;
        else part = 1;
    }
    pair = custom ? pairs[part] : preset(scheme,part);
    if (pair == SAME_INK) pair = pairs[0];
    if (invisible(part,pair)) return 0x70;
    if (color != SELECTED) return pair;
    return (pair&7) == (pair>>4) ? 0x70 : ((pair&7)<<4) | (pair>>4);
}

/* EPV1 is the original 11-byte record. EPV2 appends a custom palette flag
   and the PC color pairs. Only replace our own validated records.
   The signature and all fields must match before any setting is used. */
static int view_file(int save) {
    char path[PATH_CAP], *home = getenv("HOME");
    unsigned char record[BASE_VIEW+1+PAIRS] = "EPV1", before[sizeof record+1];
    int length = BASE_VIEW;
    int fd, i, ok;
    struct stat st;
    if (!home || !*home || strlen(home)+12 >= sizeof path) return 0;
    strcpy(path,home);
    strcat(path,"/epview.cfg");
    record[8] = 1; /* Default hidden text setting for a new palette-only file. */
    if (save) sync();
    if (!lstat(path,&st)) {
        if (!S_ISREG(st.st_mode)) return 0;
        fd = open(path,save ? O_RDWR : O_RDONLY);
        if (fd < 0) return 0;
        length = read(fd,before,sizeof before);
        if (length == sizeof record && !memcmp(before,"EPV2",4) && before[BASE_VIEW] < 2) {
            for (i=BASE_VIEW+1; i<length; ++i) if (before[i] > 127 &&
                !(before[i] == SAME_INK && (i == BASE_VIEW+2 || i == BASE_VIEW+4))) { close(fd); return 0; }
        } else if (length != BASE_VIEW || memcmp(before,record,4)) {
            close(fd);
            return 0;
        }
        for (i=4; i<11; ++i) {
            if (before[i] >= (i==9 ? sizeof schemes / sizeof *schemes : i==10 ? 128 : 2)) {
                close(fd);
                return 0;
            }
        }
        if (!save) {
            close(fd);
            view_settings.spaces = before[4];
            view_settings.tabs = before[5];
            view_settings.paragraph_marks = before[6];
            tty_fonts = (before[10] & 64) != 0;
            view_settings.printed_breaks = before[7] && !tty_fonts;
            view_settings.hidden_text = before[8];
            scheme = before[9];
            custom = length > BASE_VIEW && before[BASE_VIEW];
            if (custom) for (i=0; i<PAIRS; ++i) {
                pairs[i] = before[BASE_VIEW+1+i];
                if (invisible(i,pairs[i])) pairs[i] = preset(scheme,i);
            }
            view_settings.layout = before[10] & 1;
            view_settings.ribbon = !(before[10] & 2);
            view_settings.status_bar = !(before[10] & 4);
            view_settings.vertical_scroll = !(before[10] & 8);
            view_settings.horizontal_scroll = !(before[10] & 16);
            view_settings.line_numbers = !(before[10] & 32);
            return 1;
        }
        if (save == 2) memcpy(record,before,BASE_VIEW);
        if (lseek(fd,0,SEEK_SET) != 0) { close(fd); return 0; }
    } else {
        if (!save) return 0;
        fd = open(path,O_CREAT|O_EXCL|O_WRONLY,0600);
        if (fd < 0) return 0;
    }
    /* Color OK saves the palette without committing other pending choices. */
    if (save == 1) {
        record[4] = view_settings.spaces;
        record[5] = view_settings.tabs;
        record[6] = view_settings.paragraph_marks;
        record[7] = view_settings.printed_breaks;
        record[8] = view_settings.hidden_text;
        /* Keep old 0/1 records valid. Each additional bit hides one control. */
        record[10] = view_settings.layout | !view_settings.ribbon * 2 | !view_settings.status_bar * 4 |
            !view_settings.vertical_scroll * 8 | !view_settings.horizontal_scroll * 16 | !view_settings.line_numbers * 32 | tty_fonts * 64;
    }
    record[9] = scheme;
    if (custom || length > BASE_VIEW) {
        record[3] = '2';
        record[BASE_VIEW] = custom;
        memcpy(record+BASE_VIEW+1,pairs,sizeof pairs);
        length = sizeof record;
    }
    ok = write(fd,record,length) == length;
    return close(fd) == 0 && ok;
}

/* Batch printing and list generation never depend on screen settings. */
void load_view(int local_text) {
    view_settings.ribbon = view_settings.status_bar = view_settings.line_numbers = 1;
    view_settings.vertical_scroll = view_settings.horizontal_scroll = 1;
    view_settings.hidden_text = 1;
    if (!view_file(0) && local_text && hp200lx()) {
        /* Black and White with distinct ink and paper for the LCD
           hotkeys, buttons, scroll bars and dialog edges as well. */
        static const unsigned char controls[] = {
            0x70,0x0f,0x70,0x70,0x70,0x00,0x70,0x07,0x70,0x07,0x07
        };
        int i;
        scheme = 3;
        for (i=0; i<11; ++i) pairs[i] = preset(scheme,i);
        memcpy(pairs+11,controls,sizeof controls);
        custom = 1;
    }
}

/* Search direction and screen marks are session preferences, outside
   the undo history. They never change bytes stored in the document. */
void options(int k) {
    long values[14];
    if (k == PRINTER_SETUP) {
        values[0] = tty_fonts;
        values[1] = view_settings.printed_breaks;
        values[2] = 0;
        if (!form(k,values,0)) return;
        tty_fonts = values[0];
        view_settings.printed_breaks = !tty_fonts && values[1];
        message = tty_fonts ? "Printer fonts: TTY" : "Printer fonts: PDF";
        if (values[2] && !view_file(1)) message = "Cannot save preferences in HOME.";
    } else if (k == SEARCH_OPTIONS) {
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
        values[8] = view_settings.ribbon;
        values[9] = view_settings.status_bar;
        values[10] = view_settings.vertical_scroll;
        values[11] = view_settings.horizontal_scroll;
        values[12] = view_settings.line_numbers;
        values[13] = 0;
        if (!form(k,values,0)) return;
        if (values[13]) {
            if (!edit_colors((int)values[5])) return;
        } else if (values[5] != scheme) custom = 0;
        view_settings.spaces = values[0];
        view_settings.tabs = values[1];
        view_settings.paragraph_marks = values[2];
        view_settings.printed_breaks = !tty_fonts && values[3];
        view_settings.hidden_text = values[4];
        scheme = values[5];
        view_settings.layout = values[6];
        view_settings.ribbon = values[8];
        view_settings.status_bar = values[9];
        view_settings.vertical_scroll = values[10];
        view_settings.horizontal_scroll = values[11];
        view_settings.line_numbers = values[12];
        if (values[7] || values[13]) message = view_file(values[7] ? 1 : 2) ? "Saved preferences." : "Cannot save preferences in HOME.";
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

/* Breaks and style actions are mutually exclusive. Keep the short list
   in one window and accept the initial letter as well as the arrow keys. */
int choose_action(int command) {
    static const char *const breaks[] = {
        "Page break", "Column break", "Next page section", "Same page section",
        "Even page section", "Odd page section"
    };
    static const char *const styles[] = {
        "Letters", "Paragraph", "Section", "Edit from cursor", "Delete definition", "Change definition"
    };
    static const unsigned char types[] = {
        BREAK_PAGE, BREAK_COLUMN, BREAK_NEXT_PAGE, BREAK_SAME_PAGE, BREAK_EVEN_PAGE, BREAK_ODD_PAGE
    };
    int split = command == CHOOSE_BREAK;
    int i = action_list(split ? "Break" : command == RECORD_STYLE ? "Record Style" : "Define Styles",
                        split ? breaks : styles,command == RECORD_STYLE ? 3 : 6);
    return i < 0 ? -1 : split ? types[i] : (styles[i][0]|32);
}

/* Select by mouse, arrows or the first letter of the label. */
int action_list(const char *title, const char *const *items, int n) {
    int chosen = 0;
    dialog_title(5,title);
    for (;;) {
        int i, k;
        for (i=0; i<n; ++i) overlay(6+i,items[i],NULL,i == chosen);
        dialog_end(6+n,"Up/Down  Choose    Enter  OK    Esc  Cancel");
        k = mouse_key();
        if (k == CLICK) {
            if (mouse_y == 6+n && mouse_x >= 42) k = mouse_x < 52 ? 13 : 27;
            else if (mouse_y >= 6 && mouse_y < 6+n && mouse_x >= 13 && mouse_x < 67) {
                chosen = mouse_y-6;
                k = 13;
            }
        }
        if (k == 27 || k < 0) return -1;
        if (k == UP || k == BACK_TAB) chosen = (chosen+n-1)%n;
        else if (k == DOWN || k == 9) chosen = (chosen+1)%n;
        else if (k == 13 || k == 10) break;
        else {
            for (i=0; i<n; ++i) if ((items[i][0]|32) == (k|32)) break;
            if (i < n) { chosen = i; break; }
        }
    }
    return chosen;
}
