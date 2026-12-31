#ifndef EP_PATHS_H
#define EP_PATHS_H
#include <stddef.h>

/* On success return the FAT sector size, or zero for MINIX, if requested. */
const char *output_path(const char *path, int *fat_sector);
int linked_picture(void *document, const char *name, char *path, size_t room);
int linked_sheet(char *document, const char *name, char *path, size_t room);
#endif
