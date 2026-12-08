/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  RMTEST.EXE - real-mode client for #19, test 1 (real-mode callback round
 *  trip). Run it as AFSRV's child:  afsrv rmtest
 *
 *  Finds the server with the INT 2Fh install check, sends PING commands
 *  through the command block and the real-mode callback, and checks
 *  results, registers, stack and memory. Reports the round-trip latency
 *  and the largest free DOS block (run it once without AFSRV to get the
 *  baseline for the memory overhead).
 *
 *  Build (OpenWatcom, 16-bit DOS, small model):
 *      wcl -bt=dos -ms -3 -ox -fe=rmtest.exe rmtest.c
 */

#include <dos.h>
#include <i86.h>
#include <stdio.h>
#include <string.h>

#include "afsrv.h"

static unsigned checks, failures;

static void check(int ok, const char *what)
{
	checks++;
	if (!ok)
		failures++;
	printf("%s %s\n", ok ? "PASS" : "FAIL", what);
}

static void (__far *g_entry)(void);
static unsigned short g_regs[11];
static unsigned short g_sp_before;

/* Loads known values into all general and segment registers (except DS,
 * which must stay valid), far-calls the server and captures every register
 * afterwards. g_regs: DI SI BP SP BX DX CX AX ES DS FLAGS. */
static void call_and_capture(void)
{
	_asm {
		push bp
		push si
		push di
		push es
		push ds
		mov g_sp_before, sp
		mov ax, 1357h
		mov es, ax
		mov ax, 789Ah
		mov bx, 1234h
		mov cx, 2345h
		mov dx, 3456h
		mov si, 4567h
		mov di, 5678h
		mov bp, 6789h
		call dword ptr g_entry
		pushf
		push ds
		push es
		pusha
		mov bp, sp
		mov ax, [bp+22]
		mov ds, ax
		mov bx, offset g_regs
		mov cx, 11
		xor di, di
	copy:
		mov ax, [bp+di]
		mov [bx+di], ax
		add di, 2
		loop copy
		add sp, 22
		pop ds
		pop es
		pop di
		pop si
		pop bp
	}
}

static unsigned long bios_ticks(void)
{
	return *(volatile unsigned long __far *)MK_FP(0x40, 0x6C);
}

static unsigned largest_dos_block_paras(void)
{
	union REGS r;
	r.h.ah = 0x48;
	r.x.bx = 0xFFFF;
	intdos(&r, &r);
	return r.x.bx;
}

/* One PING; returns 1 if every result field is as expected. */
static int ping(AfSrvBlock __far *b, unsigned long token, unsigned short seq)
{
	const unsigned long before = b->callCount;
	b->op = AF_OP_PING;
	b->size = AF_PING_SIZE;
	b->token = token;
	b->reply = 0;
	b->seq = seq;
	b->status = 0xFFFF;
	g_entry();
	return b->status == AF_OK && b->reply == (token ^ AF_PING_XOR) &&
	       b->seqOut == seq && b->busy == 0 && b->callCount == before + 1;
}

static unsigned char canary[512];

int main(void)
{
	union REGS r;
	struct SREGS s;
	char line[120];

	printf("RMTEST: largest free DOS block %u KB\n", largest_dos_block_paras() / 64);

	memset(&s, 0, sizeof(s));
	r.x.ax = AFSRV_MPX_CHECK;
	r.x.bx = 0;
	r.x.di = 0;
	int86x(0x2F, &r, &r, &s);
	if (r.h.al != 0xFF || r.x.bx != AFSRV_MPX_SIG) {
		printf("RMTEST: AFSRV not found (AL=%02X BX=%04X)\n", r.h.al, r.x.bx);
		return 2;
	}
	check(1, "INT 2Fh install check finds the server");

	AfSrvBlock __far *b = (AfSrvBlock __far *)MK_FP(s.es, r.x.di);
	unsigned char __far *raw = (unsigned char __far *)b;
	check(b->magic[0] == AFSRV_MAGIC0 && b->magic[1] == AFSRV_MAGIC1 &&
	              b->magic[2] == AFSRV_MAGIC2 && b->magic[3] == AFSRV_MAGIC3,
	      "command block magic AFSV");
	check(b->version == AFSRV_VERSION && b->blockSize == AFSRV_BLOCK_BYTES,
	      "protocol version and block size");
	check(b->entrySeg != 0, "callback address published");
	printf("RMTEST: block %04X:%04X, callback %04X:%04X\n", s.es, r.x.di,
	       b->entrySeg, b->entryOff);
	g_entry = (void (__far *)(void))MK_FP(b->entrySeg, b->entryOff);

	memset(canary, 0x3C, sizeof(canary));

	check(ping(b, 0x12345678ul, 1), "single PING: status, reply, sequence, busy, call count");

	/* Registers and stack across the callback */
	b->op = AF_OP_PING;
	b->size = AF_PING_SIZE;
	b->token = 0xCAFEF00Dul;
	call_and_capture();
	sprintf(line, "registers preserved (DI=%04X SI=%04X BP=%04X BX=%04X DX=%04X CX=%04X AX=%04X ES=%04X)",
	        g_regs[0], g_regs[1], g_regs[2], g_regs[4], g_regs[5], g_regs[6], g_regs[7], g_regs[8]);
	check(g_regs[0] == 0x5678 && g_regs[1] == 0x4567 && g_regs[2] == 0x6789 &&
	              g_regs[4] == 0x1234 && g_regs[5] == 0x3456 && g_regs[6] == 0x2345 &&
	              g_regs[7] == 0x789A && g_regs[8] == 0x1357,
	      line);
	check(g_regs[3] + 6 == g_sp_before, "stack pointer preserved");
	check(b->status == AF_OK && b->reply == (0xCAFEF00Dul ^ AF_PING_XOR),
	      "PING from the register test answered");

	/* Error paths */
	unsigned long count = b->callCount;
	b->op = 0x7777;
	b->status = 0xFFFF;
	g_entry();
	check(b->status == AF_ERR_UNKNOWN_OP && b->callCount == count + 1,
	      "unknown operation rejected");
	b->op = AF_OP_PING;
	b->size = 4;
	b->status = 0xFFFF;
	g_entry();
	check(b->status == AF_ERR_BAD_SIZE, "PING with wrong size rejected");

	/* Re-entry protection: a call while busy is refused, nothing else changes */
	count = b->callCount;
	b->busy = 1;
	b->size = AF_PING_SIZE;
	b->reply = 0;
	b->status = 0xFFFF;
	g_entry();
	check(b->status == AF_ERR_BUSY && b->callCount == count && b->reply == 0,
	      "call while busy refused without side effects");
	b->busy = 0;

	/* 1000 round trips */
	unsigned bad = 0, i;
	for (i = 0; i < 1000; i++)
		if (!ping(b, 0x9E3779B9ul * (i + 1), (unsigned short)(i + 100)))
			bad++;
	sprintf(line, "1000 PING round trips (%u wrong)", bad);
	check(bad == 0, line);

	/* Memory: guard area of the block and our own data untouched */
	unsigned guard_bad = 0;
	for (i = AFSRV_GUARD_OFFSET; i < AFSRV_BLOCK_BYTES; i++)
		if (raw[i] != 0xC5)
			guard_bad++;
	check(guard_bad == 0, "command block guard area untouched");
	unsigned canary_bad = 0;
	for (i = 0; i < sizeof(canary); i++)
		if (canary[i] != 0x3C)
			canary_bad++;
	check(canary_bad == 0, "client data untouched");

	/* Latency: at least 2 seconds (36 BIOS ticks) of back-to-back PINGs */
	unsigned long n = 0, t0, t1;
	b->op = AF_OP_PING;
	b->size = AF_PING_SIZE;
	t0 = bios_ticks();
	while (bios_ticks() == t0) {
	}
	t0 = bios_ticks();
	do {
		for (i = 0; i < 500; i++)
			g_entry();
		n += 500;
		t1 = bios_ticks();
	} while (t1 - t0 < 36 && n < 2000000ul);
	const unsigned long us_x10 = (unsigned long)((t1 - t0) * 549254.0 / n);
	printf("LATENCY %lu.%lu us per round trip (%lu calls in %lu ticks)\n",
	       us_x10 / 10, us_x10 % 10, n, t1 - t0);
	check(b->status == AF_OK && b->busy == 0, "server still healthy after the latency run");

	printf("SUMMARY %u checks, %u failed\n", checks, failures);
	return failures ? 1 : 0;
}
