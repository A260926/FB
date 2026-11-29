; Disassembly of file: tests/fixtures/rel_bounds.o
; Mon Nov 30 08:27:07 2026
; Mode: 64 bits
; Syntax: YASM/NASM
; Instruction set: 8086, x64

default rel

global rel_bounds: function


SECTION .text   align=4 execute                         ; section number 1, code

rel_bounds:; Function begin
        mov     edi, edi                                ; 0000 _ 89. FF
        cmp     edi, 2                                  ; 0002 _ 83. FF, 02
        ja      ?_004                                   ; 0005 _ 77, 22
        lea     rdx, [rel ?_005]                        ; 0007 _ 48: 8D. 15, 00000000(rel)
        movsxd  rax, dword [rdx+rdi*4]                  ; 000E _ 48: 63. 04 BA
        add     rax, rdx                                ; 0012 _ 48: 01. D0
        jmp     rax                                     ; 0015 _ FF. E0

?_001:  mov     eax, 10                                 ; 0017 _ B8, 0000000A
        ret                                             ; 001C _ C3

?_002:  mov     eax, 20                                 ; 001D _ B8, 00000014
        ret                                             ; 0022 _ C3

?_003:  mov     eax, 30                                 ; 0023 _ B8, 0000001E
        ret                                             ; 0028 _ C3
; rel_bounds End of function

?_004:  ; Local function
        mov     eax, 4294967295                         ; 0029 _ B8, FFFFFFFF
        ret                                             ; 002E _ C3

        mov     eax, 99                                 ; 002F _ B8, 00000063
        ret                                             ; 0034 _ C3


SECTION .rodata align=4 noexecute                       ; section number 2, const

?_005:                                                  ; switch/case jump table
        dd ?_001-$                                      ; 0000 _ 00000000 (rel)
        dd ?_002-$+4H                                   ; 0004 _ 00000000 (rel)
        dd ?_003-$+8H                                   ; 0008 _ 00000000 (rel)

        dd rel_bounds-$+3BH                             ; 000C _ 00000000 (rel)


