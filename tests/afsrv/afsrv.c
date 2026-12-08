/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  AFSRV.EXE - AF server stub for #19, test 1 (real-mode callback round trip).
 *
 *  A 32-bit DJGPP DPMI client that:
 *    1. allocates the command block in DOS memory (DPMI 0100h),
 *    2. allocates a real-mode callback (DPMI 0303h, via DJGPP's RETF wrapper),
 *    3. installs a tiny real-mode INT 2Fh stub for the install check,
 *    4. starts the program named on its command line as its child,
 *    5. answers PING commands through the callback while the child runs,
 *    6. restores everything when the child exits.
 *
 *  No VBE/AF yet: this only proves the transport (see tests/afsrv/README.md).
 *
 *  Build: i586-pc-msdosdjgpp-gcc -O2 -Wall -o afsrv.exe afsrv.c
 *  Usage: afsrv <program> [args...]
 */

#include <crt0.h>
#include <dpmi.h>
#include <go32.h>
#include <process.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/farptr.h>
#include <sys/movedata.h>
#include <stddef.h>

#include "afsrv.h"

/* Everything touched by the callback must stay resident. */
int _crt0_startup_flags = _CRT0_FLAG_LOCK_MEMORY;

static unsigned long block_lin;
static unsigned long busy_rejects;

#define BLK(field) (block_lin + offsetof(AfSrvBlock, field))

static void handler(__dpmi_regs *r)
{
	(void)r; /* registers pass through unchanged */

	if (_farpeekb(_dos_ds, BLK(busy))) {
		/* Never re-enter: report and leave the running call alone. */
		busy_rejects++;
		_farpokew(_dos_ds, BLK(status), AF_ERR_BUSY);
		return;
	}
	_farpokeb(_dos_ds, BLK(busy), 1);

	_farpokel(_dos_ds, BLK(callCount), _farpeekl(_dos_ds, BLK(callCount)) + 1);
	_farpokew(_dos_ds, BLK(seqOut), _farpeekw(_dos_ds, BLK(seq)));

	unsigned short status = AF_OK;
	switch (_farpeekw(_dos_ds, BLK(op))) {
	case AF_OP_PING:
		if (_farpeekw(_dos_ds, BLK(size)) != AF_PING_SIZE) {
			status = AF_ERR_BAD_SIZE;
			break;
		}
		_farpokel(_dos_ds, BLK(reply), _farpeekl(_dos_ds, BLK(token)) ^ AF_PING_XOR);
		break;
	default: status = AF_ERR_UNKNOWN_OP; break;
	}
	_farpokew(_dos_ds, BLK(status), status);
	_farpokeb(_dos_ds, BLK(busy), 0);
}

static unsigned largest_dos_block_paras(void)
{
	__dpmi_regs r;
	memset(&r, 0, sizeof(r));
	r.h.ah = 0x48;
	r.x.bx = 0xFFFF;
	__dpmi_int(0x21, &r);
	return r.x.bx;
}

int main(int argc, char **argv)
{
	if (argc < 2) {
		printf("usage: afsrv <program> [args...]\n");
		return 1;
	}

	__dpmi_version_ret ver;
	__dpmi_get_version(&ver);
	__dpmi_free_mem_info mem_before;
	__dpmi_get_free_memory_information(&mem_before);
	const unsigned dos_before = largest_dos_block_paras();

	printf("AFSRV: DPMI %d.%02d, %s, CPU %d86\n", ver.major, ver.minor,
	       (ver.flags & 2) ? "real mode for reflected interrupts" : "V86 mode",
	       ver.cpu);

	int block_sel = 0;
	const int block_seg = __dpmi_allocate_dos_memory(AFSRV_BLOCK_BYTES / 16, &block_sel);
	if (block_seg == -1) {
		printf("AFSRV: cannot allocate DOS memory for the command block\n");
		return 1;
	}
	block_lin = (unsigned long)block_seg * 16;

	static __dpmi_regs cb_regs;
	_go32_dpmi_seginfo cb = {0};
	cb.pm_offset = (unsigned long)handler;
	if (_go32_dpmi_allocate_real_mode_callback_retf(&cb, &cb_regs) != 0) {
		printf("AFSRV: cannot allocate a real-mode callback\n");
		__dpmi_free_dos_memory(block_sel);
		return 1;
	}

	/* Block: zero it, fill the guard area, write the header. */
	static unsigned char init[AFSRV_BLOCK_BYTES];
	memset(init, 0, sizeof(init));
	memset(init + AFSRV_GUARD_OFFSET, 0xC5, AFSRV_BLOCK_BYTES - AFSRV_GUARD_OFFSET);
	AfSrvBlock *h = (AfSrvBlock *)init;
	h->magic[0] = AFSRV_MAGIC0;
	h->magic[1] = AFSRV_MAGIC1;
	h->magic[2] = AFSRV_MAGIC2;
	h->magic[3] = AFSRV_MAGIC3;
	h->version = AFSRV_VERSION;
	h->blockSize = AFSRV_BLOCK_BYTES;
	h->entryOff = cb.rm_offset;
	h->entrySeg = cb.rm_segment;
	h->stubOff = AFSRV_STUB_OFFSET;

	/* INT 2Fh stub:
	 *   cmp ax,0DA00h / jne chain / mov al,0FFh / mov bx,'AF'
	 *   push cs / pop es / xor di,di / iret
	 *   chain: jmp far cs:[old] */
	__dpmi_raddr old2f;
	__dpmi_get_real_mode_interrupt_vector(0x2F, &old2f);
	const unsigned old_ptr = AFSRV_STUB_OFFSET + 20;
	const unsigned char stub[24] = {
	        0x3D, 0x00, 0xDA,             /* cmp ax, 0DA00h */
	        0x75, 0x0A,                   /* jne chain */
	        0xB0, 0xFF,                   /* mov al, 0FFh */
	        0xBB, 0x46, 0x41,             /* mov bx, 'AF' */
	        0x0E,                         /* push cs */
	        0x07,                         /* pop es */
	        0x31, 0xFF,                   /* xor di, di */
	        0xCF,                         /* iret */
	        0x2E, 0xFF, 0x2E,             /* jmp far cs:[old] */
	        (unsigned char)(old_ptr & 0xFF), (unsigned char)(old_ptr >> 8),
	        (unsigned char)(old2f.offset16 & 0xFF), (unsigned char)(old2f.offset16 >> 8),
	        (unsigned char)(old2f.segment & 0xFF), (unsigned char)(old2f.segment >> 8),
	};
	memcpy(init + AFSRV_STUB_OFFSET, stub, sizeof(stub));
	dosmemput(init, sizeof(init), block_lin);

	__dpmi_raddr new2f = {(unsigned short)AFSRV_STUB_OFFSET, (unsigned short)block_seg};
	__dpmi_set_real_mode_interrupt_vector(0x2F, &new2f);

	__dpmi_free_mem_info mem_after;
	__dpmi_get_free_memory_information(&mem_after);
	printf("AFSRV: block %04X:0000, callback %04X:%04X, INT 2Fh %04X:%04X\n",
	       block_seg, cb.rm_segment, cb.rm_offset, block_seg, AFSRV_STUB_OFFSET);
	printf("AFSRV: largest DOS block %u KB at start, %u KB after setup; "
	       "DPMI free %lu KB at start, %lu KB after setup\n",
	       dos_before / 64, largest_dos_block_paras() / 64,
	       mem_before.largest_available_free_block_in_bytes / 1024,
	       mem_after.largest_available_free_block_in_bytes / 1024);
	fflush(stdout);

	const int rc = spawnvp(P_WAIT, argv[1], argv + 1);

	__dpmi_set_real_mode_interrupt_vector(0x2F, &old2f);
	const unsigned long calls = _farpeekl(_dos_ds, BLK(callCount));
	_go32_dpmi_free_real_mode_callback(&cb);
	__dpmi_free_dos_memory(block_sel);

	if (rc == -1) {
		printf("AFSRV: cannot start %s\n", argv[1]);
		return 1;
	}
	printf("AFSRV: child exit code %d, %lu calls handled, %lu busy rejects\n",
	       rc, calls, busy_rejects);
	return rc;
}
