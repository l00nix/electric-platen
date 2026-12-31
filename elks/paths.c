#include "paths.h"
#include <sys/stat.h>
#include <sys/mount.h>
#include <string.h>
#include <watcom/syselks.h>

/* ELKS supplies the current ustatfs syscall number in its Watcom headers.
   The medium-model libc lacks the C entry point. DS is the data segment. */
static int volume_info(dev_t dev, struct statfs *fs) {
    syscall_res result = sys_call3(SYS_ustatfs,dev,(unsigned)fs,UF_NOFREESPACE);
    __syscall_return(int,result);
}

/* The ELKS FAT driver looks up lowercase short names, but truncates names
   on create and unlink. Never let that turn a save into a different file. */
static int short_name(const char *path) {
    const char *s = strrchr(path, '/');
    int part = 0, ext = 0;
    for (s = s ? s + 1 : path; *s; ++s) {
        if (*s == '.') {
            if (ext || !part) return 0;
            ext = 1;
            part = 0;
        } else if (++part > (ext ? 3 : 8) || *s <= ' ' || *s >= 127 ||
                   (*s >= 'A' && *s <= 'Z') || strchr("\"*+,/:;<=>?[\\]|", *s)) return 0;
    }
    return part != 0;
}

/* Reject aliases before creation, also for a short name that would grow
   past the MINIX filename limit when its extension becomes .BAK. */
const char *output_path(const char *path, int *fat_sector) {
    struct stat st;
    struct statfs fs;
    char parent[260];
    const char *slash = strrchr(path, '/'), *name = slash ? slash+1 : path;
    const char *dot = strrchr(name, '.');
    size_t len = name - path;
    if (len >= sizeof parent || !*name || strchr(name, ':') || strchr(name, 92))
        return "Invalid filename.";
    if (strlen(name) == 12 && !strcasecmp(name+8,".tmp") &&
        (!strncasecmp(name,"eptmp",5) || !strncasecmp(name,"epsav",5) || !strncasecmp(name,"epold",5)) &&
        name[5] >= '0' && name[5] <= '9' && name[6] >= '0' && name[6] <= '9' &&
        name[7] >= '0' && name[7] <= '9')
        return "Reserved temporary name.";
    memcpy(parent,path,len);
    parent[len] = 0;
    if (stat(len ? parent : ".", &st) || !S_ISDIR(st.st_mode) ||
        volume_info(st.st_dev, &fs) < 0 ||
        (fs.f_type != FST_MINIX && fs.f_type != FST_MSDOS)) return "Check the output directory.";
    if (fs.f_type == FST_MSDOS && (fs.f_bsize <= 0 || fs.f_bsize > 32767 ||
        (fs.f_bsize & (fs.f_bsize-1)))) return "Invalid sector size.";
    if (fat_sector) *fat_sector = fs.f_type == FST_MSDOS ? (int)fs.f_bsize : 0;
    if (fs.f_type == FST_MSDOS && !short_name(path)) return "Use a lowercase 8.3 name on FAT.";
    if (fs.f_type == FST_MINIX && (strlen(name) > 14 || (dot ? (size_t)(dot-name) : strlen(name)) > 10))
        return "Use up to 10 letters in the name and 14 with the extension.";
    return NULL;
}

/* Only follow picture or style links to regular files next to the
   document. DOS links often use capitals even on a lowercase FAT mount. */
static int nearby(void *document, const char *name, char *path, size_t room, int sheet) {
    const char *slash = strrchr(document,'/'), *dot = strrchr(name,'.');
    size_t i, prefix = slash ? (size_t)(slash-(const char *)document)+1 : 0;
    struct stat st;
    int pass;
    if (!dot || dot == name || (sheet ? strcasecmp(dot,".sty") : (strcasecmp(dot,".pcx") && strcasecmp(dot,".scr"))) ||
        strlen(name) > 14 || prefix + strlen(name) >= room || strpbrk(name,"/\\:")) return 0;
    memcpy(path,document,prefix);
    strcpy(path+prefix,name);
    for (pass=0; pass<3; ++pass) {
        if (!lstat(path,&st) && S_ISREG(st.st_mode)) return 1;
        for (i=prefix; path[i]; ++i) {
            if (!pass && path[i] >= 'A' && path[i] <= 'Z') path[i] += 32;
            if (pass && path[i] >= 'a' && path[i] <= 'z') path[i] -= 32;
        }
    }
    return 0;
}

/* Resolve the picture for either print preview or PDF. */
int linked_picture(void *document, const char *name, char *path, size_t room) {
    return nearby(document,name,path,room,0);
}

/* Only the last component of a DOS style-sheet path is portable. */
int linked_sheet(char *document, const char *name, char *path, size_t room) {
    const char *s;
    for (s=name; *s; ++s) if (*s == '/' || *s == 92 || *s == ':') name = s+1;
    return nearby(document,name,path,room,1);
}
