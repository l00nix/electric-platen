/* Scan directories a screen at a time. Never change the process's working
   directory: that would move relative document and scratch-file paths. */
#include "commands.h"
#include <dirent.h>
#include <string.h>
#include <sys/stat.h>

enum { ROWS = 10, NAME = 14, ROOM = PATH_CAP };

/* Close each scan before returning to the keyboard. The last slot tells
   the caller whether the next page exists. */
static int scan_names(char *folder, int start, char names[][NAME+2], uint32_t sizes[]) {
    struct dirent *entry;
    int count = 0;
    size_t prefix = strlen(folder);
    DIR *dir = opendir(prefix ? folder : ".");
    if (!dir) return -1;
    while ((entry = readdir(dir)) != NULL) {
        int len = strlen(entry->d_name);
        struct stat st;
        if (!len || len > NAME || !strcmp(entry->d_name,".") || prefix+len+1 >= ROOM) continue;
        if (start) { --start; continue; }
        if (count == ROWS) { ++count; break; }
        strcpy(names[count],entry->d_name);
        strcpy(folder+prefix,entry->d_name);
        sizes[count] = NONE;
        if (!stat(folder,&st)) {
            if (S_ISDIR(st.st_mode)) strcat(names[count],"/");
            else if (S_ISREG(st.st_mode)) sizes[count] = st.st_size;
        }
        folder[prefix] = 0;
        ++count;
    }
    closedir(dir);
    return count;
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
    overlay(15,"Up/Down Choose   Enter OK   Esc Cancel",NULL,1);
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

/* Select a name or return an open directory for the user to type into. */
static int browse(char *path) {
    char folder[ROOM], names[ROWS][NAME+2];
    uint32_t sizes[ROWS];
    const char *slash = strrchr(path,'/');
    int page = 0, choice = 0, n = 0, rescan = 1;
    size_t prefix = slash ? (size_t)(slash-path)+1 : 0;
    memcpy(folder,path,prefix);
    folder[prefix] = 0;
    for (;;) {
        int j, k, shown;
        if (rescan) {
            n = scan_names(folder,page,names,sizes);
            if (n < 0) { message = "Cannot read directory."; return 0; }
            rescan = 0;
        }
        shown = n > ROWS ? ROWS : n;
        if (choice >= shown) choice = shown ? shown-1 : 0;
        prefix = strlen(folder);
        overlay(4,prefix ? folder + (prefix > 44 ? prefix-44 : 0) : "./",NULL,1);
        for (j=0; j<ROWS; ++j) {
            char size[18] = "";
            if (j < shown && sizes[j] != NONE) strcpy(decimal(size,sizes[j])," bytes");
            overlay(j+5,j < shown ? names[j] : "",size,j == choice && shown);
        }
        overlay(15,"Enter Open  PgUp/Dn  Backspace Up  Tab Type",NULL,1);
        k = list_key(&choice,shown);
        if (k < 0 || k == 27) return 0;
        if (k == 9) { strcpy(path,folder); return 1; }
        if (k == 8 || k == 127) {
            parent(folder);
            page = choice = 0;
            rescan = 1;
        } else if ((k == 13 || k == 10) && shown) {
            const char *name = names[choice];
            if (!strchr(name,'/')) {
                strcpy(path,folder);
                strcat(path,name);
                return 2;
            }
            if (!strcmp(name,"../")) parent(folder);
            else strcat(folder,name);
            page = choice = 0;
            rescan = 1;
        } else if (k == HOME) { page = choice = 0; rescan = 1; }
        else if ((k == NEXT || (k == DOWN && choice == ROWS-1)) && n > ROWS) {
            page += ROWS;
            choice = 0;
            rescan = 1;
        } else if ((k == PRIOR || (k == UP && !choice)) && page) {
            page -= ROWS;
            choice = k == UP ? ROWS-1 : 0;
            rescan = 1;
        } else if (k == UP && choice) --choice;
        else if (k == DOWN && choice+1 < shown) ++choice;
        else if (k >= '!' && k <= 126 && shown) {
            for (j=1; j<=shown; ++j) {
                int pick = (choice+j)%shown;
                if ((names[pick][0]|32) == (k|32)) { choice = pick; break; }
            }
        }
    }
}

/* Tab lists the folder of the current path. A second Tab returns just
   the folder with its trailing slash, ready for a new filename. */
int file_prompt(const char *caption, char *path) {
    int append = 0;
    for (;;) {
        int result = entry(caption,path,PATH_CAP,append ? 3 : 2);
        if (result != 9) return result && *path;
        result = browse(path);
        display();
        if (result != 1) return result == 2;
        append = 1;
    }
}
