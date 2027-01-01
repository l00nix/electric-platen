/* Display choices shared by command-line and /bootopts MODE selection.
 * A negative result means an unrecognised name. */
#ifndef DISPLAY_H
#define DISPLAY_H

#define TEXT 0
#define CGA 6
#define EGA 16
#define VGA 18
#define HWVGA 0x112

int display_option(const char *arg);
int display_default(const char *mode);
int display_open(int mode);
void display_close(void);
void display_clear(void);

#ifdef __ELKS__
int vga_hwinit(void);
void vga_hwterm(void);
#endif
#endif
