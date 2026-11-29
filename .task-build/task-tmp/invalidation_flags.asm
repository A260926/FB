; Disassembly of file: tests/fixtures/invalidation_flags.o
; Mon Nov 30 08:27:07 2026
; Mode: 64 bits
; Syntax: YASM/NASM
; Instruction set: 8086, x64

default rel

global flags_clobber: function


SECTION .text   align=4 execute                         ; section number 1, code

flags_clobber:; Function begin
        mov     edi, edi                                ; 0000 _ 89. FF
        cmp     edi, 1                                  ; 0002 _ 83. FF, 01
        ja      ?_005                                   ; 0005 _ 77, 22
        add     edi, 1                                  ; 0007 _ 83. C7, 01
; Note: Address is not rip-relative
        jmp     near [abs ?_006+rdi*8]                  ; 000A _ FF. 24 FD, 00000000(d)

?_001:  mov     eax, 10                                 ; 0011 _ B8, 0000000A
        ret                                             ; 0016 _ C3

?_002:  mov     eax, 20                                 ; 0017 _ B8, 00000014
        ret                                             ; 001C _ C3

?_003:  mov     eax, 30                                 ; 001D _ B8, 0000001E
        ret                                             ; 0022 _ C3

?_004:  mov     eax, 40                                 ; 0023 _ B8, 00000028
        ret                                             ; 0028 _ C3
; flags_clobber End of function

?_005:  ; Local function
        mov     eax, 4294967295                         ; 0029 _ B8, FFFFFFFF
        ret                                             ; 002E _ C3


SECTION .rodata align=8 noexecute                       ; section number 2, const

?_006:                                                  ; switch/case jump table
        dq ?_001                                        ; 0000 _ 0000000000000000 (d)
        dq ?_002                                        ; 0008 _ 0000000000000000 (d)
        dq ?_003                                        ; 0010 _ 0000000000000000 (d)
        dq ?_004                                        ; 0018 _ 0000000000000000 (d)


