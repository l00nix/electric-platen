/* Shared ELKS console input for editing and print preview. */
#include "commands.h"
#include <unistd.h>
#include "codepage.h"
#include <sys/select.h>

volatile int stopped;
int shifted;
unsigned char input_bytes[32];
unsigned next_byte, received;

/* Read the tail of a function key, allowing a single Escape to cancel. */
static int get_byte(int tail) {
    int count;
    if (stopped) return -1;
    if (next_byte < received) return input_bytes[next_byte++];
    if (tail) {
        fd_set input;
        struct timeval wait = {0, 180000};
        FD_ZERO(&input); FD_SET(0, &input);
        if (select(1, &input, NULL, NULL, &wait) <= 0) return -2;
    }
    count = read(0, input_bytes, sizeof input_bytes);
    if (count > 0) {
        next_byte = 1;
        received = count;
        return input_bytes[0];
    }
    stopped = 1;
    return -1;
}

/* Local keyboards use the IBM character set. For serial and network
   terminals read one UTF-8 sequence without consuming the next command. */
static int character(int c) {
    uint32_t ch;
    int left, byte;
    if (local_pc) ch = letter_from_byte(c,437);
    else {
        if (c < 194 || c >= 245) return BAD_LETTER;
        left = c < 224 ? 1 : c < 240 ? 2 : 3;
        ch = c & (63 >> left);
        while (left--) {
            int next = get_byte(1);
            if (next < 128 || next > 191) {
                if (next >= 0 && next_byte && input_bytes[next_byte-1] == next) --next_byte;
                return BAD_LETTER;
            }
            ch = ch*64 + (next & 63);
        }
        if (ch < 128 || (c >= 224 && ch < 2048) || (c >= 240 && ch < 65536UL))
            return BAD_LETTER;
    }
    byte = byte_from_letter(ch,ed.document.code_page);
    return byte < 128 ? BAD_LETTER : byte;
}

/* ELKS sends ESC a through ESC j, terminals usually send CSI number tilde. */
int key(void) {
    int c = get_byte(0), n = 0, modifier = 0;
    shifted = 0;
    if (c >= 128) return character(c);
    if (c != 27) return c;
    c = get_byte(1);
    /* A second command can arrive in the same read as Escape. */
    if (c >= 0 && c <= 27) { --next_byte; return 27; }
    if (c == '[' || c == 'O') {
        c = get_byte(1);
        if (c == '[') {
            c = get_byte(1);
            return c == 'A' ? HELP : c == 'B' ? PICK_FONT : c == 'C' ? FIND_NEXT :
                   c == 'D' ? PICK_SIZE : c == 'E' ? GO_PAGE : 0;
        }
        while (c >= '0' && c <= '9') {
            n = (n % 100) * 10 + c - '0';
            c = get_byte(1);
        }
        if (c == ';') {
            c = get_byte(1);
            while (c >= '0' && c <= '9') {
                modifier = (modifier % 10)*10 + c-'0';
                c = get_byte(1);
            }
            shifted = modifier == 2 || modifier == 6;
            if (modifier == 5 || modifier == 6) {
                if (c == 'D') return PREV_WORD;
                if (c == 'C') return NEXT_WORD;
                if (c == 'A') return PREV_PARA;
                if (c == 'B') return NEXT_PARA;
                if (c == 'H') return TOP;
                if (c == 'F') return BOTTOM;
            }
            if (modifier == 2 && ((c == '~' && n == 13) || c == 'R')) return FIND_PREVIOUS;
        }
        if (c == 'Z') return BACK_TAB;
        if (c == '~') {
            switch (n) {
            case 1: case 7: return HOME;
            case 4: case 8: return END;
            case 2: return OVERTYPE;
            case 3: return DEL;
            case 5: return PRIOR;
            case 6: return NEXT;
            case 11: return HELP;
            case 12: return PICK_FONT;
            case 13: return FIND_NEXT;
            case 14: return PICK_SIZE;
            case 15: return GO_PAGE;
            case 17: return RULER;
            case 18: return SHOW_ALL;
            case 19: return MARK_TEXT;
            case 20: return PAGE;
            case 21: return MENU;
            default: return 0;
            }
        }
    }
    switch (c) {
    case 'A': return UP;
    case 'B': return DOWN;
    case 'C': return RIGHT;
    case 'D': return LEFT;
    case 'H': return HOME;
    case 'F': return END;
    case 'j': case '0': return MENU;
    case 'a': case 'P': return HELP;
    case 'b': case 'Q': return PICK_FONT;
    case 'c': case 'R': return FIND_NEXT;
    case 'd': case 'S': return PICK_SIZE;
    case 'e': return GO_PAGE;
    case 'f': return RULER;
    case 'g': return SHOW_ALL;
    case 'h': return MARK_TEXT;
    case 'i': return PAGE;
    default: return 27;
    }
}

/* Append a 32-bit count without pulling formatted I/O into the editor. */
char *decimal(char *out, uint32_t n) {
    char digits[10];
    int count = 0;
    do {
        digits[count++] = '0' + n%10;
        n /= 10;
    } while (n);
    while (count) *out++ = digits[--count];
    *out = 0;
    return out;
}

/* Poll for Escape between pages. Do not discard a buffered command. */
int cancelled(void) {
    if (stopped) return 1;
    if (next_byte == received) {
        fd_set inputs;
        struct timeval now = {0,0};
        int count;
        FD_ZERO(&inputs);
        FD_SET(0,&inputs);
        if (select(1,&inputs,NULL,NULL,&now) <= 0) return 0;
        count = read(0,input_bytes,sizeof input_bytes);
        if (count <= 0) return 0;
        next_byte = 0;
        received = count;
    }
    if (input_bytes[next_byte] != 27) return 0;
    if (next_byte+1 != received) return 0;
    ++next_byte;
    return 1;
}
