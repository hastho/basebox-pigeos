/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  32-bit side of the 16->32 adapter for #19 test 2 (PM16TEST.EXE).
 *
 *  Runs in a 32-bit code segment whose base equals the AF block's 32-bit
 *  data segment. The 16-bit caller has already switched SS:ESP to the
 *  block's 32-bit stack and far-called this code (16-bit return address).
 *
 *  Call descriptor at block offset 0x10:
 *      +0  func    32-bit near address to call
 *      +4  nargs   number of 32-bit cdecl arguments (0..8)
 *      +8  args[8]
 *      +40 result  EAX after the call
 *      +44 ebx     loaded into EBX before the call (VBE/AF InitDriver)
 *
 *  Assemble: i586-pc-msdosdjgpp-as --32 thunk32.S -o thunk32.o
 *            i586-pc-msdosdjgpp-objcopy -O binary -j .text thunk32.o thunk32.bin
 *            xxd -i -n thunk32_bin thunk32.bin > thunk32.h
 */
	.code32
	.text
thunk:
	pushal
	pushl	%ds
	pushl	%es
	movw	%ss, %ax
	movw	%ax, %ds
	movw	%ax, %es
	movl	$0x10, %esi
	movl	4(%esi), %ecx
1:	testl	%ecx, %ecx
	jz	2f
	pushl	4(%esi,%ecx,4)
	decl	%ecx
	jmp	1b
2:	movl	44(%esi), %ebx
	call	*(%esi)
	movl	$0x10, %esi
	movl	4(%esi), %ecx
	leal	(%esp,%ecx,4), %esp
	movl	%eax, 40(%esi)
	popl	%es
	popl	%ds
	popal
	lretw
