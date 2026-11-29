; Disassembly of file: tests/fixtures/invalidation.o
; Mon Nov 30 08:27:07 2026
; Mode: 64 bits
; Syntax: YASM/NASM
; Instruction set: 8086, x64

default rel

global invalidation: function


SECTION .text   align=4 execute                         ; section number 1, code

invalidation:; Function begin
        mov     edi, edi                                ; 0000 _ 89. FF
        cmp     edi, 1                                  ; 0002 _ 83. FF, 01
        ja      ?_005                                   ; 0005 _ 77, 21
        xor     ecx, ecx                                ; 0007 _ 31. C9
; Note: Address is not rip-relative
        jmp     near [abs ?_006+rdi*8]                  ; 0009 _ FF. 24 FD, 00000000(d)

?_001:  mov     eax, 10                                 ; 0010 _ B8, 0000000A
        ret                                             ; 0015 _ C3

?_002:  mov     eax, 20                                 ; 0016 _ B8, 00000014
        ret                                             ; 001B _ C3

?_003:  mov     eax, 30                                 ; 001C _ B8, 0000001E
        ret                                             ; 0021 _ C3

?_004:  mov     eax, 40                                 ; 0022 _ B8, 00000028
        ret                                             ; 0027 _ C3
; invalidation End of function

?_005:  ; Local function
        mov     eax, 4294967295                         ; 0028 _ B8, FFFFFFFF
        ret                                             ; 002D _ C3


SECTION .rodata align=8 noexecute                       ; section number 2, const

?_006:                                                  ; switch/case jump table
        dq ?_001                                        ; 0000 _ 0000000000000000 (d)
        dq ?_002                                        ; 0008 _ 0000000000000000 (d)
        dq ?_003                                        ; 0010 _ 0000000000000000 (d)
        dq ?_004                                        ; 0018 _ 0000000000000000 (d)


