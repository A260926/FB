; Disassembly of file: tests/fixtures/shared_bounds.o
; Mon Nov 30 08:27:07 2026
; Mode: 64 bits
; Syntax: YASM/NASM
; Instruction set: 8086, x64

default rel

global shared_two: function
global shared_all: function


SECTION .text   align=4 execute                         ; section number 1, code

shared_two:; Function begin
        mov     edi, edi                                ; 0000 _ 89. FF
        cmp     edi, 1                                  ; 0002 _ 83. FF, 01
        ja      ?_003                                   ; 0005 _ 77, 13
; Note: Address is not rip-relative
        jmp     near [abs ?_007+rdi*8]                  ; 0007 _ FF. 24 FD, 00000000(d)

?_001:  mov     eax, 10                                 ; 000E _ B8, 0000000A
        ret                                             ; 0013 _ C3

?_002:  mov     eax, 20                                 ; 0014 _ B8, 00000014
        ret                                             ; 0019 _ C3
; shared_two End of function

?_003:  ; Local function
        mov     eax, 4294967295                         ; 001A _ B8, FFFFFFFF
        ret                                             ; 001F _ C3

shared_all:; Function begin
        mov     edi, edi                                ; 0020 _ 89. FF
        cmp     edi, 3                                  ; 0022 _ 83. FF, 03
        ja      ?_006                                   ; 0025 _ 77, 13
; Note: Address is not rip-relative
        jmp     near [abs ?_007+rdi*8]                  ; 0027 _ FF. 24 FD, 00000000(d)

?_004:  mov     eax, 30                                 ; 002E _ B8, 0000001E
        ret                                             ; 0033 _ C3

?_005:  mov     eax, 40                                 ; 0034 _ B8, 00000028
        ret                                             ; 0039 _ C3
; shared_all End of function

?_006:  ; Local function
        mov     eax, 4294967295                         ; 003A _ B8, FFFFFFFF
        ret                                             ; 003F _ C3


SECTION .rodata align=8 noexecute                       ; section number 2, const

?_007:                                                  ; switch/case jump table
        dq ?_001                                        ; 0000 _ 0000000000000000 (d)
        dq ?_002                                        ; 0008 _ 0000000000000000 (d)
        dq ?_004                                        ; 0010 _ 0000000000000000 (d)
        dq ?_005                                        ; 0018 _ 0000000000000000 (d)


