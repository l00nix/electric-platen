/* Share the real-mode far segment with the other dialogs and preview. */
#pragma code_seg("EP_FILES", "FAR_DATA")
/* Scan directories a screen at a time. Never change the process's working
   directory: that would move relative document and scratch-file paths. */
#include "commands.h"
#include <dirent.h>
#include <time.h>
#include <string.h>
#include <sys/stat.h>

enum { ROWS = 10, NAME = 14, ROOM = PATH_CAP };

/* Keep one small page from each pane. File metadata is read once per page. */
enum { PER_PAGE = 8 };
typedef struct {
    char dirs[PER_PAGE][NAME+2], files[PER_PAGE][NAME+1];
    uint32_t sizes[PER_PAGE];
    time_t dates[PER_PAGE];
    int count[2], more[2];
} Listing;

/* Always close the directory before waiting for input on a removable drive. */
static int scan_names(char *folder, int *skip, Listing *list, int filter) {
    struct dirent *entry;
    int seen[2] = {0,0};
    size_t prefix = strlen(folder);
    DIR *dir = opendir(prefix ? folder : ".");
    if (!dir) return 0;
    memset(list,0,sizeof *list);
    while ((entry = readdir(dir)) != NULL) {
        const char *name = entry->d_name, *dot;
        int len = strlen(name), file, index;
        struct stat st;
        if (!len || len > NAME || !strcmp(name,".") || prefix+len+1 >= ROOM) continue;
        strcpy(folder+prefix,name);
        file = stat(folder,&st);
        folder[prefix] = 0;
        if (file || (!S_ISDIR(st.st_mode) && !S_ISREG(st.st_mode))) continue;
        file = !S_ISDIR(st.st_mode);
        if (file && filter != 3) {
            dot = strrchr(name,'.');
            if (!dot || ((filter == 2 || strcasecmp(dot,".doc")) &&
                         (filter == 1 || strcasecmp(dot,".txt")))) continue;
        }
        if (seen[file]++ < skip[file]) continue;
        index = list->count[file];
        if (index == PER_PAGE) {
            list->more[file] = 1;
            if (list->more[0] && list->more[1]) break;
            continue;
        }
        ++list->count[file];
        if (file) {
            strcpy(list->files[index],name);
            list->sizes[index] = st.st_size;
            list->dates[index] = st.st_mtime;
        } else strcat(strcpy(list->dirs[index],name),"/");
    }
    closedir(dir);
    return 1;
}

/* Move up without growing a path with repeated name/../ pairs. */
static void parent(char *folder) {
    size_t n = strlen(folder);
    char *base;
    if (n == 1 && folder[0] == '/') return;
    if (n) folder[n-1] = 0;
    base = strrchr(folder,'/');
    base = base ? base+1 : folder;
    if (!n || !strcmp(base,"..") || !strcmp(base,".")) {
        if (n) folder[n-1] = '/';
        if (n + 3 < ROOM) strcat(folder,"../");
    } else *base = 0;
}

/* Click a row to select it. Navigation keys still work without a mouse. */
static int list_key(int *row, int shown) {
    int k = mouse_key();
    if (k == CLICK && mouse_y == 15 && mouse_x >= 42) return mouse_x < 52 ? 13 : 27;
    if (k == CLICK && mouse_x >= 14 && mouse_x < 65 && mouse_y >= 5 && mouse_y < 5+shown) {
        *row = mouse_y-5;
        return 13;
    }
    return k;
}

/* Navigate the ten-row lists of styles and bookmarks. */
int list_move(int *row, int count) {
    int i = *row, first = i/ROWS*ROWS, chosen = i-first;
    int k;
    dialog_end(15,"Up/Down  Choose    Enter  OK    Esc  Cancel");
    k = list_key(&chosen,count-first < ROWS ? count-first : ROWS);
    if (k == 27 || k < 0) return -1;
    if (k == 13 || k == 10) { *row = first+chosen; return 1; }
    if (k == UP) i = i ? i-1 : count-1;
    if (k == DOWN) i = i+1 == count ? 0 : i+1;
    if (k == PRIOR || k == HOME) i = k == HOME || i < ROWS ? 0 : i-ROWS;
    if (k == NEXT || k == END) i = k == END || i+ROWS >= count ? count-1 : i+ROWS;
    *row = i;
    return 0;
}

/* Two digits for the date, independent of the host locale. */
static void two(char *s, int v) {
    s[0] = '0'+v/10%10;
    s[1] = '0'+v%10;
}

/* Let the user type a path even when the folder cannot be listed. */
int file_prompt(const char *caption, char *path, int *as_text) {
    static const char *const views[] = {"Documents","Word","Text","All files"};
    char folder[ROOM];
    Listing list;
    const char *slash = strrchr(path,'/');
    int page[2] = {0,0}, choice = 0, rescan = 1, pane = -1, append = 0;
    int save = *caption == 'S' || *caption == 'P';
    int filter = as_text ? 1+*as_text : *caption == 'O' ? 0 : 3;
    size_t prefix = slash ? (size_t)(slash-path)+1 : 0;
    memcpy(folder,path,prefix);
    folder[prefix] = 0;
    for (;;) {
        int j, k;
        prefix = strlen(folder);
        if (rescan) {
            if (!scan_names(folder,page,&list,filter))
                return entry(caption,path,ROOM,0) && *path;
            rescan = 0;
            if (pane >= 0 && choice >= list.count[pane]) choice = 0;
        }
        dialog_title(1,caption);
        overlay(2,"File name",pane < 0 ? NULL : path+(strlen(path)>24 ? strlen(path)-24 : 0),0);
        overlay(3,"Folder",NULL,0);
        overlay(4,prefix ? folder+(prefix > 50 ? prefix-50 : 0) : "./",NULL,0);
        overlay(5,"Folders          Files          Size       Changed",NULL,0);
        for (j=0; j<PER_PAGE; ++j) {
            char size[12] = "", date[10] = "";
            if (j < list.count[1]) {
                struct tm *tm = localtime(list.dates+j);
                decimal(size,list.sizes[j]);
                if (tm && list.dates[j]) {
                    strcpy(date,"00/00/00");
                    two(date,tm->tm_mon+1);
                    two(date+3,tm->tm_mday);
                    two(date+6,tm->tm_year);
                }
            }
            file_row(j+6,pane < 0 || j != choice ? 0 : pane ? 30 : 13,
                     list.dirs[j],list.files[j],size,date);
        }
        overlay(14,as_text ? "Type   F2  Change format" : "Show   F2  Change filter",views[filter],0);
        dialog_end(15,save ? "Tab Next  Enter Save  Esc Cancel  PgUp/Dn Page  Backspace Up" :
                           "Tab Next  Enter Open  Esc Cancel  PgUp/Dn Page  Backspace Up");
        if (pane < 0) {
            k = field_input(2,25,41,path,ROOM,append ? 7 : 6);
            append = 1;
            if (!k) return 0;
            if (k == 1 || (k == CLICK && mouse_y == 15 && mouse_x >= 42 && mouse_x < 52)) {
                struct stat st;
                if (!*path || stat(path,&st) || !S_ISDIR(st.st_mode)) return *path != 0;
                prefix = strlen(path);
                if (path[prefix-1] != '/') {
                    if (prefix+1 >= ROOM) continue;
                    strcat(path,"/");
                }
                k = 0;
            }
            if (k == DOWN) k = 9;
            slash = strrchr(path,'/');
            prefix = slash ? (size_t)(slash-path)+1 : 0;
            if (prefix != strlen(folder) || strncmp(folder,path,prefix)) {
                memcpy(folder,path,prefix);
                folder[prefix] = 0;
                page[0] = page[1] = 0;
                rescan = 1;
            }
        } else k = mouse_key();
        if (k == CLICK) {
            if (mouse_y == 2) { pane = -1; continue; }
            if (mouse_y == 14) k = PICK_FONT;
            else if (mouse_y == 15 && mouse_x >= 42) {
                if (mouse_x >= 52) return 0;
                if (pane < 0) return *path != 0;
                k = 13;
            } else if (mouse_y >= 6 && mouse_y < 6+PER_PAGE && !rescan) {
                pane = mouse_x >= 30;
                choice = mouse_y-6;
                if (choice >= list.count[pane]) { choice = 0; continue; }
                k = 13;
            } else continue;
        }
        if (k < 0 || k == 27) return 0;
        if (k == PICK_FONT) {
            if (as_text) {
                char *dot = strrchr(path,'.');
                *as_text = !*as_text;
                filter = 1+*as_text;
                if (dot && (!strcasecmp(dot,".doc") || !strcasecmp(dot,".txt")))
                    strcpy(dot,*as_text ? ".txt" : ".doc");
            } else filter = (filter+1)%4;
            page[1] = choice = 0;
            rescan = 1;
        } else if (k == 9 || k == BACK_TAB) {
            if (k == BACK_TAB) pane = pane < 0 ? (list.count[0] ? 0 : 1) : pane ? -1 : 1;
            else pane = pane < 0 ? 1 : pane == 1 && list.count[0] ? 0 : -1;
            choice = 0;
        } else if (k == LEFT || k == RIGHT) {
            pane = k == RIGHT;
            choice = 0;
        } else if (pane < 0) continue;
        else if (k == 8 || k == 127 || ((k == 13 || k == 10) && list.count[pane])) {
            if (k == 8 || k == 127 || (!pane && !strcmp(list.dirs[choice],"../"))) parent(folder);
            else if (pane) {
                strcat(strcpy(path,folder),list.files[choice]);
                return 1;
            } else strcat(folder,list.dirs[choice]);
            strcpy(path,folder);
            page[0] = page[1] = choice = 0;
            rescan = 1;
        } else if (k == HOME) { page[pane] = choice = 0; rescan = 1; }
        else if ((k == NEXT || (k == DOWN && choice == PER_PAGE-1)) && list.more[pane]) {
            page[pane] += PER_PAGE;
            choice = 0;
            rescan = 1;
        } else if ((k == PRIOR || (k == UP && !choice)) && page[pane]) {
            page[pane] -= PER_PAGE;
            choice = k == UP ? PER_PAGE-1 : 0;
            rescan = 1;
        } else if (k == UP && choice) --choice;
        else if (k == DOWN && choice+1 < list.count[pane]) ++choice;
        else if (k >= '!' && k <= 126) {
            int count = list.count[pane];
            for (j=1; j<=count; ++j) {
                int pick = (choice+j)%count;
                char ch = pane ? list.files[pick][0] : list.dirs[pick][0];
                if ((ch|32) == (k|32)) { choice = pick; break; }
            }
        }
    }
}
