.set ALIGN,    1<<0
.set MEMINFO,  1<<1
.set VIDEO,    1<<2
.set FLAGS,    ALIGN | MEMINFO | VIDEO
.set MAGIC,    0x1BADB002
.set CHECKSUM, -(MAGIC + FLAGS)

.section .multiboot, "a"
.align 4
.long MAGIC
.long FLAGS
.long CHECKSUM
/* aout kludge fields (unused by ELF, kept as 0) */
.long 0
.long 0
.long 0
.long 0
.long 0
/* Graphics mode request: 0 = linear framebuffer */
.long 0
.long 800
.long 600
.long 32

.section .bss
.align 16
stack_bottom:
.skip 16384
stack_top:

.section .text
.global _start
.type _start, @function
_start:
    mov $stack_top, %esp
    cli

    push %ebx
    push %eax
    call kernel_main

    cli
.hang:
    hlt
    jmp .hang