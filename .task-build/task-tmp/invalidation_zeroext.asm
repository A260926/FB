; Disassembly of file: tests/fixtures/invalidation_zeroext.o
; Mon Nov 30 08:27:07 2026
; Mode: 64 bits
; Syntax: YASM/NASM
; Instruction set: 8086, x64

default rel

global no_zeroext: function


SECTION .text   align=4 execute                         ; section number 1, code

no_zeroext:; Function begin
        cmp     edi, 1                                  ; 0000 _ 83. FF, 01
        ja      ?_005                                   ; 0003 _ 77, 1F
; Note: Address is not rip-relative
        jmp     near [abs ?_006+rdi*8]                  ; 0005 _ FF. 24 FD, 00000000(d)

?_001:  mov     eax, 10                                 ; 000C _ B8, 0000000A
        ret                                             ; 0011 _ C3

?_002:  mov     eax, 20                                 ; 0012 _ B8, 00000014
        ret                                             ; 0017 _ C3

?_003:  mov     eax, 30                                 ; 0018 _ B8, 0000001E
        ret                                             ; 001D _ C3

?_004:  mov     eax, 40                                 ; 001E _ B8, 00000028
        ret                                             ; 0023 _ C3
; no_zeroext End of function

?_005:  ; Local function
        mov     eax, 4294967295                         ; 0024 _ B8, FFFFFFFF
        ret                                             ; 0029 _ C3


SECTION .rodata align=8 noexecute                       ; section number 2, const

?_006:                                                  ; switch/case jump table
        dq ?_001                                        ; 0000 _ 0000000000000000 (d)
        dq ?_002                                        ; 0008 _ 0000000000000000 (d)
        dq ?_003                                        ; 0010 _ 0000000000000000 (d)
        dq ?_004                                        ; 0018 _ 0000000000000000 (d)


