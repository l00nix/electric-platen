#ifndef EP_ELKS_COMMANDS_H
#define EP_ELKS_COMMANDS_H

#include "edit.h"
#include "lines.h"
#include "entries.h"
#include "style_sheet.h"

#define CTRL(c) ((c) & 31)
#define NONE 0xffffffffUL
enum { UP = 256, DOWN, RIGHT, LEFT, HOME, END, DEL, PRIOR, NEXT, MENU, HELP,
       CENTER, FLUSH_LEFT, FLUSH_RIGHT, JUSTIFY, TOP, BOTTOM,
       FIND_NEXT, REPLACE_ALL, WORD_COUNT, GO_LINE,
       PAGE, CHOOSE_BREAK, FONT, PARAGRAPH, TABS, BORDER, HEADER, FRAME,
       MARGINS, COLUMNS, PAGE_NUMBERS, SEARCH_OPTIONS, VIEW_OPTIONS, INDEX_OPTIONS, CONTENTS_OPTIONS, PICTURE, RUNNING,
       FOOTNOTE, ANNOTATION, OTHER_END, BOOKMARK, GOTO_MARK, REMOVE_MARK, FILE_INSERT,
       MARK_ENTRY, HEADING, MAKE_INDEX, MAKE_TOC, ATTACH, APPLY_STYLE, DETACH,
       PDF_EXPORT, PRINT_FILE, OVERTYPE, PREV_WORD, NEXT_WORD, PREV_PARA, NEXT_PARA,
       FIND_PREVIOUS, CLICK, DRAG, TOGGLE_LAYOUT, ABOUT, DEFINE_STYLE, GO_PAGE,
       BAD_LETTER, BACK_TAB, RULER, DROP, SHOW_ALL, SHOW_RULER, BREAKS, PICK_FONT, PICK_SIZE,
       MARK_TEXT, GO_PARA, RIBBON_SWITCH, STATUS_SWITCH, PRINTER_SETUP, PRINT_DEVICE, MANUAL, RECORD_STYLE };

extern Editor ed;
extern LineBreaker layout;
extern uint32_t pos, top, mark;
extern const char *message;
uint32_t begin(void);
uint32_t finish(void);
int ask(const char *question);
enum { PATH_CAP = 241 };
int entry(const char *caption, char *text, unsigned capacity, int form);
int list_move(int *row, int count);
int file_prompt(const char *caption, char *path, int *as_text);
int prompt(const char *caption, char *text, unsigned capacity);
void jump_to(uint32_t place);
void display(void);
void recolor(void);
void swatches(int part);
char *decimal(char *out, uint32_t n);
void show_number(const char *what, uint32_t n);
int search_command(int k);
void word_count(void);
void manual(void);
void go_to(int line);
void go_to_text(const char *s, int line);
int settings(int k, Style *style);
int action_list(const char *title, const char *const *items, int count);
int ruler_tab(int *values);
void options(int k);
void load_view(int local_text);
extern unsigned char tty_fonts;
const char *font_label(int font, char *text);
int scheme_ink(int color);
int list_options(int index, ListLook *look);
extern int match_case, whole_word, backwards;
int insert_command(int k);
int mark_entry(int k);
int add_picture(char *document);
int picture_options(const char *name, const char *file);
int sheet_command(int k, char *document);
const char *read_styles(char *document, const char *name, uint16_t *number);
int choose_action(int command);
void dialog_field(int y, const char *name, const char *value, int active, int kind);
void file_row(int y, int x, const char *folder, const char *name, const char *size, const char *date);
void dialog_title(int y, const char *name);
void dialog_end(int y, const char *hint);
void dialog_hint(const char *hint);
unsigned count_folios(int *complete);
void overlay(int y, const char *left, const char *right, int chosen);
int field_input(int y, int x, int width, char *text, int capacity, int form);
extern volatile int stopped;
extern int shifted;
extern unsigned char input_bytes[32];
extern unsigned next_byte, received;
/* The DOS size validator in font_lists.c is independent of its window API. */
int font_size_value(const char *text, int *half_points);
int key(void);
int cancelled(void);
extern int interactive, local_pc;
int query_prompt(const char *caption, char *text, unsigned capacity);
extern int mouse_x, mouse_y, ruler_drag;
void mouse_start(int last);
void mouse_end(void);
int mouse_key(void);
int pending(void);
void pointer(int on);

#endif
