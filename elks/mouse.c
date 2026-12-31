/* Optional Microsoft-compatible three-byte serial mouse. Use the ELKS
   MOUSE_PORT convention, with no implicit probe of a serial console. */
#include "commands.h"
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <termios.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/select.h>

static int port = -1, limit;
static struct termios saved;
int mouse_x = 39, mouse_y = 8, ruler_drag;

/* Ignore the mouse identification string sent when the port opens.
   ELKS TCSETSF sets the line parameters but leaves queued data intact. */
static void discard_id(void) {
    int count;
    for (count=0; count<80;) {
        struct timeval quiet = {0,120000};
        unsigned char data[16];
        int n;
        fd_set inputs;
        FD_ZERO(&inputs);
        FD_SET(port,&inputs);
        if (select(port+1,&inputs,NULL,NULL,&quiet) <= 0) break;
        n = read(port,data,sizeof data);
        if (n <= 0) break;
        count += n;
    }
}

/* Only take a named serial device, never an alias of the current tty. */
void mouse_start(int last) {
    struct termios raw;
    struct stat input, device;
    const char *name = getenv("MOUSE_PORT");
    const char *type = getenv("MOUSE_TYPE");
    limit = last;
    if (!name || !*name || (type && strcmp(type,"ms"))) return;
    if (strncmp(name,"/dev/ttyS",9) || name[9] < '0' || name[9] > '3' || name[10] ||
        fstat(0,&input) || lstat(name,&device) || !S_ISCHR(device.st_mode) ||
        input.st_rdev == device.st_rdev) return;
    port = open(name,O_RDWR|O_EXCL|O_NOCTTY|O_NONBLOCK);
    if (port >= 0) {
        if (!tcgetattr(port,&saved) && fcntl(port,F_SETFD,FD_CLOEXEC) >= 0) {
            raw = saved;
            raw.c_iflag = raw.c_lflag = 0;
            raw.c_cflag = (raw.c_cflag & ~(CSIZE | PARENB | CSTOPB)) | CREAD | CS8;
            raw.c_cc[VMIN] = 1;
            raw.c_cc[VTIME] = 0;
            if (!cfsetispeed(&raw,B1200) && !tcsetattr(port,TCSAFLUSH,&raw)) {
                discard_id();
                return;
            }
        }
        close(port);
        port = -1;
    }
    message = "Cannot open mouse. Continuing with keyboard.";
}

/* Leave the serial line as it was before starting the editor. */
void mouse_end(void) {
    if (port >= 0) {
        tcsetattr(port,TCSANOW,&saved);
        close(port);
        port = -1;
    }
}

/* Re-synchronise on bit 6. Count motion in fractions of a text cell. */
static int motion(unsigned char byte) {
    static int x = 39*3, y = 8*5, buttons;
    static unsigned char head, low, part;
    int pressed, changed;
    if (byte & 64) { head = byte; part = 1; return 0; }
    if (!part) return 0;
    if (part == 1) { low = byte; ++part; return 0; }
    part = 0;
    x += (signed char)((head << 6) | (low & 63));
    y += (signed char)(((head & 12) << 4) | (byte & 63));
    if (x < 0) x = 0;
    if (x >= 79*3) x = 79*3-1;
    if (y < 0) y = 0;
    if (y >= limit*5) y = limit*5-1;
    changed = mouse_x != x/3 || mouse_y != y/5;
    mouse_x = x/3;
    mouse_y = y/5;
    pressed = head & ~buttons;
    if (ruler_drag && (buttons & 32) && !(head & 32)) {
        buttons = head & 48;
        return DROP;
    }
    buttons = head & 48;
    if (pressed & 16) return MENU;
    if (pressed & 32) return CLICK;
    return changed && (buttons & 32) ? DRAG : 0;
}

/* Let Draft count a few more lines only while both inputs are idle. */
int pending(void) {
    fd_set inputs;
    struct timeval now = {0,0};
    if (stopped || next_byte != received) return 1;
    FD_ZERO(&inputs);
    FD_SET(0,&inputs);
    if (port >= 0) FD_SET(port,&inputs);
    return select(port >= 0 ? port+1 : 1,&inputs,NULL,NULL,&now) != 0;
}

/* Draw the pointer only while waiting. Commands, prompts and the paper
   engine continue to read the ordinary keyboard stream. */
int mouse_key(void) {
    while (port >= 0 && !stopped && next_byte == received) {
        fd_set inputs;
        int ready, count, i, event = 0;
        unsigned char data[3];
        FD_ZERO(&inputs);
        FD_SET(0,&inputs);
        FD_SET(port,&inputs);
        pointer(1);
        ready = select(port+1,&inputs,NULL,NULL,NULL);
        pointer(0);
        if (ready < 0) { mouse_end(); break; }
        if (FD_ISSET(0,&inputs)) break;
        count = read(port,data,sizeof data);
        if (count <= 0) { mouse_end(); break; }
        for (i=0; i<count; ++i) {
            int action = motion(data[i]);
            if (action) event = action;
        }
        if (event) return event;
    }
    return key();
}
