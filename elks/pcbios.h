/* Only call bios() after ruling out protected mode. */
/* As in ELKS vga-hwinit.c, skip SMSW on 8086/186. Restore FLAGS first. */
static unsigned protected_mode(void);
#pragma aux protected_mode = "pushf" "pushf" "pop ax" "and ax,0fffh" \
    "push ax" "popf" "pushf" "pop ax" "popf" "and ax,0f000h" \
    "cmp ax,0f000h" "mov ax,0" "je done" 0x0f 0x01 0xe0 "and ax,1" \
    "done:" value [ax];

static unsigned bios(unsigned ax);
#pragma aux bios = "push bp" "push ds" "push es" "int 10h" "pop es" "pop ds" "pop bp" parm [ax] value [ax] modify [bx cx dx si di];
