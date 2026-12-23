| ql_windev.s - the plug-in ROM at $C000 of the QL's WIN device (ql_windev.c).
| QDOS finds $4AFB0001 at $C000 at start-up and calls the init routine, which
| links a simple device driver (MT.LIOD). Each of the driver's routines writes
| a number to QL_EXT_CALL ($FFFE): the emulator does the work there in C, with
| the 68008's registers, and the routine goes on.
|
| Assemble (binutils-m68k-linux-gnu; tools/gen_ql_windev.sh does it all):
|   m68k-linux-gnu-as -m68000 -o w.o ql_windev.s
|   m68k-linux-gnu-objcopy -O binary w.o w.bin
        .equ    HOST, 0xfffe
        .equ    MT_ALCHP, 0x18
        .equ    MT_LIOD, 0x20
        .equ    MM_ALCHP, 0xc0
        .equ    MM_RECHP, 0xc2

        .text
base:   .long   0x4afb0001
        .word   0                       | no SuperBASIC procedures (the Next's QL core: procs)
        .word   init-base
        .word   21
        .ascii  "cMESYS WIN driver   \n"
        .even

| Init (user mode): A0 (the window) and A3 (the ROM) must come back as they were
init:   movem.l d0-d3/a0-a3,-(sp)
        moveq   #MT_ALCHP,d0
        moveq   #0x28,d1                | the driver's definition block
        moveq   #0,d2                   | owned by job 0
        trap    #1
        tst.l   d0
        bne.s   1f
        lea     io(pc),a1
        move.l  a1,0x1c(a0)
        lea     open(pc),a1
        move.l  a1,0x20(a0)
        lea     close(pc),a1
        move.l  a1,0x24(a0)
        lea     0x18(a0),a0             | the link
        moveq   #MT_LIOD,d0
        trap    #1
1:      movem.l (sp)+,d0-d3/a0-a3
        rts

| Open: A0 the name, D3 the access code. The host says ERR.NF (-7) for a name
| that is not its own; for one that is, the channel block is allocated here.
open:   move.b  #1,HOST                 | D0: 0 (it is ours) or an error
        tst.l   d0
        bne.s   9f
        moveq   #0x20,d1                | 24 bytes of IOSS header + the handle
        move.w  MM_ALCHP,a2
        jsr     (a2)                    | A0: the block (cleared)
        tst.l   d0
        bne.s   8f
        move.b  #2,HOST                 | the handle into 0x18(A0); D0 = 0
9:      rts
8:      move.b  #5,HOST                 | (no memory: the host forgets the open)
        rts

| Input / output: D0 the operation, D1 D2 A1 as the trap; A0 the channel
io:     move.b  #3,HOST
        rts

| Close: A0 the channel
close:  move.b  #4,HOST
        move.w  MM_RECHP,a2
        jsr     (a2)
        moveq   #0,d0
        rts

| The SuperBASIC procedures of the Next's QL core that do nothing here (word 4
| of the header points to them only as that core: ql_windev_install_next)
        .even
procs:  .word   2
        .word   nothing-.
        .byte   5
        .ascii  "FCOFF"
        .even
        .word   nothing-.
        .byte   4
        .ascii  "FCON"
        .even
        .word   0                       | (no more procedures)
        .word   0                       | no functions
        .word   0
nothing:
        moveq   #0,d0
        rts

| (the last word: where procs is)
        .word   procs-base
