; ELKS reads each NE fixup separately. Keep one far pointer per call
; destination in writable DGROUP. Only the kernel relocates code.
.8086
_DATA segment word public 'DATA'
DGROUP group _DATA
call_table db 'EP_CALLS'
           dw 956 dup (0ffffh)
_DATA ends
EP_START_TEXT segment word public 'CODE'
assume cs:EP_START_TEXT, ds:DGROUP
extrn _start:far
public ep_start

; Resolve the segment halves of the table and other data pointers.
ep_start:
        jmp     short relocate
        db      'EP',5
rows    dw      5 * 2 dup (0ffffh)
lastrow label word
relocate:
        push    ax
        push    bx
        push    cx
        push    si
        mov     si,offset rows
target:
        mov     ax,cs:[si]
        mov     bx,cs:[si+2]
chain:
        cmp     bx,0ffffh
        je      short done
        mov     cx,[bx]
        mov     [bx],ax
        mov     bx,cx
        jmp     short chain
done:
        add     si,4
        cmp     si,offset lastrow
        jb      short target
        pop     si
        pop     cx
        pop     bx
        pop     ax
        jmp     _start
; Medium-model Watcom passes destination, byte and count in AX, DX, BX.
; Share the repeated store with far fills (DX:AX, BX, CX).
public memset_, fmemset_, memcpy_
memset_ proc far
        push    cx
        push    es
        push    ds
        pop     es
        mov     cx,bx
        mov     bx,dx
        jmp     short fill
memset_ endp
fmemset_ proc far
        push    cx
        push    es
        mov     es,dx
fill:
        push    di
        mov     di,ax
        xchg    ax,bx
        mov     ah,al
        shr     cx,1
        rep     stosw
        adc     cx,cx
        rep     stosb
        mov     ax,bx
        pop     di
        pop     es
        pop     cx
        retf
fmemset_ endp

; Near memcpy returns the original address in AX.
memcpy_ proc far
        push    cx
        push    si
        push    di
        push    es
        push    ds
        pop     es
        mov     di,ax
        mov     si,dx
        mov     cx,bx
        shr     cx,1
        rep     movsw
        adc     cx,cx
        rep     movsb
        pop     es
        pop     di
        pop     si
        pop     cx
        retf
memcpy_ endp
EP_START_TEXT ends
end
