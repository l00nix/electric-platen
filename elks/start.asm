; ELKS reads each NE fixup separately. Let it supply the five segment
; bases, then fill the segment words linked together by calls.py.
.8086
EP_START_TEXT segment word public 'CODE'
assume cs:EP_START_TEXT
extrn _start:far
public ep_start

; Enter the normal ELKS runtime with its registers and stack intact.
ep_start:
        jmp     short relocate
        db      'EP',5
; Each row holds its segment base and one chain head per destination.
rows    dw      5 * 6 dup (0ffffh)
lastrow label word
relocate:
        push    ax
        push    bx
        push    cx
        push    si
        push    di
        push    es
        mov     si,offset rows
source:
        mov     es,cs:[si]
        mov     di,offset rows
target:
        add     si,2
        mov     bx,cs:[si]
        mov     ax,cs:[di]
chain:
        cmp     bx,0ffffh
        je      short done
        mov     cx,es:[bx]
        mov     es:[bx],ax
        mov     bx,cx
        jmp     short chain
done:
        add     di,12
        cmp     di,offset lastrow
        jb      short target
        add     si,2
        cmp     si,offset lastrow
        jb      short source
        pop     es
        pop     di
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
