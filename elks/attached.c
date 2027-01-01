/* Share the read-only far segment with the other dialogs and preview. */
#pragma code_seg("EP_STYLES", "FAR_DATA")
/* Each edit creates a private version. Undo restores the attachment in
   memory. Replacing a shared file on disk requires explicit confirmation. */
#include "style_files.h"
#include <sys/stat.h>
#include "commands.h"
#include "styles.h"
#include "paths.h"
#include <string.h>

/* Reuse the upstream file reader and the eight built-in Normal styles. */
const char *read_styles(char *document, const char *name, uint16_t *number) {
    char file[260];
    StyleSheet *sheet;
    const char *problem = NULL;
    *number = 0;
    if (!*name) return NULL;
    if (linked_sheet(document,name,file,sizeof file)) sheet = style_sheet_read(file,&problem);
    else if (is_normal_sheet_name(name)) sheet = style_sheet_normal(&problem);
    else return "Missing .sty file. Put the sheet beside the document.";
    if (!sheet) return problem ? problem : "Cannot read style sheet.";
    if (sheet->cannot_save) {
        style_sheet_release(sheet);
        return "Unsupported style sheet.";
    }
    *number = styles_add(sheet);
    return *number ? NULL : "No memory for style sheet.";
}

/* Show a short scrolling list. Draw the remark directly from its bytes
   so even a sheet with many styles needs no second allocation. */
static const Style *choose_style(const StyleSheet *sheet) {
    int i = 0;
    if (!sheet || !sheet->count) {
        message = "Attach a style sheet first.";
        return NULL;
    }
    for (;;) {
        int j, k;
        dialog_title(4,ed.document.style_sheet);
        for (j=0; j<10; ++j) {
            char label[22] = "", remark[24] = "";
            int index = i/10*10+j;
            if (index < sheet->count) {
                const Style *style = sheet->styles+index;
                int n = style->remark_length;
                char *end = decimal(label,style->code);
                *end++ = ' ';
                strcpy(end,style->key);
                strcat(end,style_kind(style->code) == STYLE_OF_LETTERS ? "  Letters" :
                           style_kind(style->code) == STYLE_OF_SECTIONS ? "  Section" : "  Paragraph");
                if (n > 22) n = 22;
                memcpy(remark,style->remark,n);
            }
            overlay(j+5,label,remark,index == i);
        }
        k = list_move(&i,sheet->count);
        if (k) return k < 0 ? NULL : sheet->styles+i;
    }
}

/* Modify a private definition. Only Done can take these properties
   to the sheet writer. Escape discards even previously accepted forms. */
static int change_style(Style *style) {
    static const char *const para[] = {"Done","Letters","Paragraph","Tabs","Borders","Frame","Header/Footer","Use cursor"};
    static const char *const section[] = {"Done","Section","Margins","Numbering","Running positions","Use cursor"};
    static const char *const letters[] = {"Done","Letters","Use cursor"};
    static const int parts[] = {0,FONT,PARAGRAPH,TABS,BORDER,FRAME,HEADER};
    static const int groups[] = {0,COLUMNS,MARGINS,PAGE_NUMBERS,RUNNING};
    int kind = style_kind(style->code);
    int count = kind == STYLE_OF_SECTIONS ? 6 : kind == STYLE_OF_LETTERS ? 3 : 8;
    for (;;) {
        int i = action_list("Change Style",kind == STYLE_OF_SECTIONS ? section :
                            kind == STYLE_OF_LETTERS ? letters : para,count);
        if (i < 0) return EDIT_NOTHING;
        if (!i) return EDIT_DONE;
        if (i == count-1) {
            Style cursor;
            message = style_at_cursor(&ed,pos,style->code,&cursor);
            if (message) return EDIT_NOTHING;
            style->letters = cursor.letters;
            style->layout = cursor.layout;
        } else {
            int result = settings(kind == STYLE_OF_SECTIONS ? groups[i] : parts[i],style);
            if (result < 0) {
                ask(message ? message : "Cannot set these properties. Press a key.");
                message = NULL;
            }
        }
    }
}

/* Write the accepted style definition and attach the resulting sheet.
   An imported remark is left byte-for-byte intact when not replaced. */
static int define_style(Attachment *a, char *document, int command) {
    const StyleSheet *sheet = styles_sheet(ed.document.shown_sheet);
    const Style *previous = NULL;
    StyleSheet *empty = NULL, *changed;
    Style style;
    char path[260], text[STYLE_REMARK+1] = "";
    const char *slash = strrchr(document,'/');
    size_t prefix = slash ? (size_t)(slash-document)+1 : 0;
    struct stat st;
    int code, k, remove, replace;
    if (!sheet && *ed.document.style_sheet) {
        message = "Resolve the missing style sheet first.";
        return EDIT_NOTHING;
    }
    k = choose_action(command);
    if (k < 0) return EDIT_NOTHING;
    remove = k == 'd';
    if (remove || k == 'e' || k == 'c') {
        previous = choose_style(sheet);
        if (!previous) return EDIT_NOTHING;
        code = previous->code;
    } else {
        if (k != 'l' && k != 'p' && k != 's') return EDIT_NOTHING;
        code = style_next_free(&ed,k == 'l' ? STYLE_OF_LETTERS :
                                  k == 'p' ? STYLE_OF_PARAGRAPHS : STYLE_OF_SECTIONS);
        if (code < 0) { message = "No free style of this kind."; return EDIT_NOTHING; }
    }
    if (remove) {
        if (style_in_use(&ed,code)) { message = "Style is in use."; return EDIT_NOTHING; }
        if ((ask("Remove this definition? Y/N") | 32) != 'y') return EDIT_NOTHING;
    } else {
        if (k == 'c') style = *previous;
        else {
            message = style_at_cursor(&ed,pos,code,&style);
            if (message) return EDIT_NOTHING;
            if (previous) {
                strcpy(style.key,previous->key);
                style.remark_length = previous->remark_length;
                memcpy(style.remark,previous->remark,sizeof style.remark);
            }
        }
        if (command == DEFINE_STYLE && k != 'e') {
            int result = change_style(&style);
            if (result <= 0) return result;
        }
        if (!prompt("Style key (0 to 2 letters)",style.key,sizeof style.key) ||
            !prompt("Remark (blank keeps old)",text,sizeof text)) return EDIT_NOTHING;
    }
    if (!prompt("Save .sty beside DOC",a->name,15)) return EDIT_NOTHING;
    if (strpbrk(a->name,"/\\:") || strlen(a->name) < 5 ||
        strcasecmp(a->name+strlen(a->name)-4,".sty") || prefix+strlen(a->name) >= sizeof path) {
        message = "Use just the .sty filename.";
        return EDIT_NOTHING;
    }
    memcpy(path,document,prefix);
    strcpy(path+prefix,a->name);
    message = output_path(path,NULL);
    if (message) return EDIT_NOTHING;
    replace = !lstat(path,&st);
    if (replace && (ask("Replace shared STY and its backup? Undo cannot restore disk. Y/N")|32) != 'y')
        return EDIT_NOTHING;
    if (!sheet) sheet = empty = style_sheet_empty(&message);
    if (!sheet) return EDIT_NOTHING;
    if (*text) message = style_set_remark(sheet,&style,text);
    changed = message ? NULL : style_sheet_change(sheet,remove ? NULL : &style,code,&message);
    style_sheet_release(empty);
    if (!changed) return EDIT_NOTHING;
    if (!style_save(changed,path,replace,&message)) {
        style_sheet_release(changed);
        return EDIT_NOTHING;
    }
    a->sheet = styles_add(changed);
    if (!a->sheet) { message = "Sheet saved. Not enough memory to attach it."; return EDIT_NOTHING; }
    return edit_attach(&ed,pos,a);
}

/* Attach or detach by the same undoable mechanism as a desktop build. */
int sheet_command(int k, char *document) {
    Attachment attachment;
    if (ed.document.text_form) {
        message = "Style sheets need a .doc file.";
        return EDIT_NOTHING;
    }
    if (k == APPLY_STYLE) {
        const Style *choice = choose_style(styles_sheet(ed.document.shown_sheet));
        return choice ? edit_apply_style(&ed,pos,begin(),finish(),choice->code) : EDIT_NOTHING;
    }
    memset(&attachment,0,sizeof attachment);
    if (k == DEFINE_STYLE || k == RECORD_STYLE) return define_style(&attachment,document,k);
    if (k == ATTACH) {
        strcpy(attachment.name,"normal.sty");
        if (!prompt("Style sheet beside DOC",attachment.name,15) || !*attachment.name) return EDIT_NOTHING;
        if (strpbrk(attachment.name,"/\\:")) {
            message = "Use just the .sty filename.";
            return EDIT_NOTHING;
        }
        if (!strcasecmp(attachment.name,ed.document.style_sheet) && ed.document.shown_sheet)
            return EDIT_NOTHING;
        message = read_styles(document,attachment.name,&attachment.sheet);
        if (message) return EDIT_NOTHING;
    } else if (!*ed.document.style_sheet) return EDIT_NOTHING;
    return edit_attach(&ed,pos,&attachment);
}
