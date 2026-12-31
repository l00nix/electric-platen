/* The interactive commands and the batch options use the live editor.
   Output cannot change the document or lose the editor's undo history. */
#include "commands.h"
#include "proof.h"
#include "paths.h"
#include "pdf_file.h"
#include "store.h"
#include "view_settings.h"
#include <string.h>
#include <unistd.h>

ConsoleCells __far cells;
ConsoleCells __far attributes;

static int interrupted;

/* A cancelled build must unwind the editor's pending list replacement. */
int list_cancelled(void) {
    if (stopped || (interactive && cancelled())) interrupted = 1;
    return interrupted;
}

/* Insert or refresh the generated paragraphs as one undoable edit. */
int generate_list(int k) {
    ListLook look = {NUMBERS_DOTTED,576,1,1};
    int result, index = k == MAKE_INDEX;
    if (ed.document.text_form || ed.document.cannot_save ||
        (*ed.document.style_sheet && !ed.document.shown_sheet)) {
        message = "Use a writable DOC with its style sheet.";
        return EDIT_NOTHING;
    }
    if (index) { look.indent = 288; look.numbers = NUMBERS_RIGHT; }
    if (interactive && !list_options(index,&look)) return EDIT_NOTHING;
    interrupted = 0;
    if (interactive) overlay(8,"Building list   Esc Cancel",NULL,1);
    typewriter = 0;
    result = make_list(&ed,&pos,index ? LIST_INDEX : LIST_CONTENTS,&look);
    typewriter = !view_settings.printed_breaks;
    if (interrupted) message = "Cancelled.";
    else if (result == EDIT_NOTHING) message = "No matching entries. Use Insert to mark them first.";
    else if (result < 0) message = "Cannot generate list.";
    return result;
}

/* Batch output takes signals. Live export also accepts Escape. */
static int stop_pdf(void *context, unsigned page) {
    (void)context;
    if (interactive) {
        char notice[52] = "Writing PDF page ";
        strcpy(decimal(notice+17,page),"    Esc  Cancel");
        dialog_hint(notice);
    }
    return stopped || (interactive && cancelled());
}

/* Use printer widths for PDF and graphical pages, fixed cells for plain
   output. The terminal is already in the requested display mode. */
const char *paper(int k, int graphics, char *path, char *destination) {
    const char *problem = NULL;
    PrintPages *pages;
    typewriter = k == PRINT_FILE || k == PRINT_DEVICE || (k == CTRL('P') && !graphics);
    pages = print_begin(&ed.document);
    if (!pages) problem = "Not enough memory to lay out the pages.";
    else {
        if (k == CTRL('P')) problem = preview(pages,graphics,path);
        else if (k == PRINT_FILE || k == PRINT_DEVICE) problem = plain_print(pages,destination,k == PRINT_DEVICE);
        else {
            int cancelled = 0;
            PdfWishes wishes;
            memset(&wishes,0,sizeof wishes);
            wishes.title = path;
            wishes.context = path;
            wishes.find_picture = linked_picture;
            wishes.must_stop = stop_pdf;
            problem = pdf_write(pages,destination,&wishes,&cancelled);
            if (cancelled) problem = "Cancelled.";
        }
        print_end(pages);
    }
    typewriter = !view_settings.printed_breaks;
    return problem;
}
