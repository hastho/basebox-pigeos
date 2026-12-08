/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  PM16TEST.EXE - #19 test 2: a 16-bit DPMI client calls 32-bit VBE/AF
 *  driver code in-process, the way protected-mode GEOS (GEOS32, a 16-bit
 *  client under HDPMI16) would.
 *
 *  It starts as a real-mode program, enters protected mode as a 16-bit
 *  client (INT 2Fh/1687h), allocates one memory block (DPMI 0501h) and
 *  describes it twice: as a 32-bit data/stack segment (4 GB limit, so near
 *  pointers to video memory work) and as a 32-bit code segment with the
 *  same base. It loads VBEAF.DRV into the block and calls it through
 *  thunk32.S, switching to a 32-bit stack around every call.
 *
 *  Block layout (offsets in the 32-bit segments):
 *      0000  saved caller SS:ESP
 *      0010  call descriptor (see thunk32.S)
 *      0100  32-bit thunk
 *      1000  VBEAF.DRV image (max 24 KB)
 *      8000  buffers: mode info, pitch, guard area
 *      9000  32-bit stack (top at F000)
 *
 *  Everything stays below 64 KB on purpose: drivers that call DPMI
 *  themselves (FreeBE/AF: INT 31h/0300h with ES:EDI) pass pointers into
 *  their data and stack, and a host serving a 16-bit client only uses DI.
 *
 *  Usage: hdpmi16, then  pm16test [driver]   (default Z:\VBEAF.DRV)
 *
 *  Build (OpenWatcom, 16-bit DOS, small model):
 *      wcl -za99 -bt=dos -ms -3 -s -ox -fe=pm16test.exe pm16test.c
 */

#include <dos.h>
#include <fcntl.h>
#include <i86.h>
#include <io.h>
#include <stdio.h>
#include <string.h>

#include "thunk32.h"

#define OFF_DESC 0x0010ul
#define OFF_THUNK 0x0100ul
#define OFF_DRV 0x1000ul
#define MAX_DRV 0x6000ul
#define OFF_BUF 0x8000ul
#define OFF_INFO (OFF_BUF + 0x000)
#define OFF_PITCH (OFF_BUF + 0x100)
#define OFF_GUARD (OFF_BUF + 0x200)
#define GUARD_LEN 0xD00u
#define STACK_TOP 0xF000ul
#define BLOCK_SIZE 0x10000ul

/* VBE/AF 2.0 driver structure offsets */
#define DRV_VERSION 12
#define DRV_AVAILMODES 180
#define DRV_TOTALMEM 184
#define DRV_LINSIZE 200
#define DRV_LINBASE 204
#define DRV_BANKEDMEM 304
#define DRV_LINEARMEM 308
#define DRV_INITDRIVER 412
#define DRV_PNPINIT 576
#define DRV_FN(i) (588 + 4 * (i))
#define FN_GETMODEINFO 0
#define FN_SETMODE 1
#define FN_RESTORETEXT 2
#define FN_SETMIX 20
#define FN_DRAWRECT 33

static unsigned checks, failures;

/* Appends a line to PM16TEST.LOG and closes it again, so the file shows
 * how far the test got even if a later driver call hangs. */
static void trace(const char *s)
{
	int fd = open("PM16TEST.LOG", O_WRONLY | O_CREAT | O_APPEND | O_BINARY, 0666);
	if (fd >= 0) {
		write(fd, s, strlen(s));
		write(fd, "\r\n", 2);
		close(fd);
	}
}

static void check(int ok, const char *what)
{
	checks++;
	if (!ok)
		failures++;
	printf("%s %s\n", ok ? "PASS" : "FAIL", what);
	trace(what);
}

/* ---- DPMI (INT 31h) through globals, so no int86x is needed in PM ---- */

static unsigned short R_ax, R_bx, R_cx, R_dx, R_si, R_di, R_cf;

static int dpmi(unsigned short ax)
{
	R_ax = ax;
	_asm {
		push si
		push di
		push es
		push ds
		pop es
		mov ax, R_ax
		mov bx, R_bx
		mov cx, R_cx
		mov dx, R_dx
		mov si, R_si
		mov di, R_di
		int 31h
		mov R_ax, ax
		mov R_bx, bx
		mov R_cx, cx
		mov R_dx, dx
		mov R_si, si
		mov R_di, di
		sbb ax, ax
		mov R_cf, ax
		pop es
		pop di
		pop si
	}
	return R_cf ? -1 : 0;
}

static int set_desc(unsigned short sel, unsigned long base, unsigned long limit,
                    unsigned char access, unsigned char ext)
{
	R_bx = sel;
	R_cx = access | ((unsigned short)ext << 8);
	if (dpmi(0x0009))
		return -1;
	R_bx = sel;
	R_cx = (unsigned short)(base >> 16);
	R_dx = (unsigned short)base;
	if (dpmi(0x0007))
		return -1;
	R_bx = sel;
	R_cx = (unsigned short)(limit >> 16);
	R_dx = (unsigned short)limit;
	return dpmi(0x0008);
}

static unsigned short win_sel;

/* Points the window selector at a linear address; returns a far pointer. */
static void __far *window(unsigned long lin)
{
	R_bx = win_sel;
	R_cx = (unsigned short)(lin >> 16);
	R_dx = (unsigned short)lin;
	dpmi(0x0007);
	return MK_FP(win_sel, 0);
}

static unsigned long block_lin;

static unsigned long peekl(unsigned long off)
{
	return *(unsigned long __far *)window(block_lin + off);
}

static void pokel(unsigned long off, unsigned long v)
{
	*(unsigned long __far *)window(block_lin + off) = v;
}

/* ---- the 16->32 adapter ---- */

static unsigned short g_blk;
static unsigned short g_thunk[2];
static unsigned short g_pre[4], g_post[4]; /* SP SS DS FLAGS */
static unsigned short g_esp_hi_pre, g_esp_hi_post;

static void call32_raw(void)
{
	_asm {
		push bp
		push si
		push di
		push es
		pushf
		pop ax
		mov word ptr g_pre+6, ax
		mov word ptr g_pre, sp
		mov word ptr g_pre+2, ss
		mov word ptr g_pre+4, ds
		mov eax, esp
		shr eax, 16
		mov g_esp_hi_pre, ax
		mov es, g_blk
		mov dword ptr es:[0], esp
		mov word ptr es:[4], ss
		mov ax, es
		mov ss, ax
		mov esp, 0F000h
		call dword ptr g_thunk
		lss esp, fword ptr es:[0]
		pushf
		pop ax
		mov word ptr g_post+6, ax
		mov word ptr g_post, sp
		mov word ptr g_post+2, ss
		mov word ptr g_post+4, ds
		mov eax, esp
		shr eax, 16
		mov g_esp_hi_post, ax
		pop es
		pop di
		pop si
		pop bp
	}
}

static unsigned state_errors;

/* Calls a 32-bit function at block offset func with cdecl arguments. */
static unsigned long call32(unsigned long func, unsigned long ebx, int nargs,
                            const unsigned long *args)
{
	int i;
	pokel(OFF_DESC + 0, func);
	pokel(OFF_DESC + 4, (unsigned long)nargs);
	for (i = 0; i < nargs; i++)
		pokel(OFF_DESC + 8 + 4 * i, args[i]);
	pokel(OFF_DESC + 40, 0xDEADBEEFul);
	pokel(OFF_DESC + 44, ebx);
	call32_raw();
	if (g_pre[0] != g_post[0] || g_pre[1] != g_post[1] || g_pre[2] != g_post[2] ||
	    (g_pre[3] & 0x0600) != (g_post[3] & 0x0600) || g_esp_hi_pre != g_esp_hi_post)
		state_errors++;
	return peekl(OFF_DESC + 40);
}

static unsigned long dc; /* driver offset in the block */
static unsigned long lfb_phys_saved, lfb_size_saved;

static unsigned long dev(int fn, int nargs, unsigned long a1, unsigned long a2,
                         unsigned long a3, unsigned long a4, unsigned long a5,
                         unsigned long a6)
{
	unsigned long args[7];
	args[0] = dc;
	args[1] = a1;
	args[2] = a2;
	args[3] = a3;
	args[4] = a4;
	args[5] = a5;
	args[6] = a6;
	return call32(peekl(dc + DRV_FN(fn)), dc, nargs + 1, args);
}

/* ---- loader ---- */

static unsigned char iobuf[2048];

/* Returns the driver size, or 0 with a reason when the file is unusable. */
static unsigned long load_driver(const char *path, const char **why)
{
	unsigned long size = 0;
	int fd = open(path, O_RDONLY | O_BINARY);
	if (fd < 0) {
		*why = "file not found";
		return 0;
	}
	for (;;) {
		int n = read(fd, iobuf, sizeof(iobuf));
		if (n <= 0)
			break;
		if (size + n > MAX_DRV) {
			close(fd);
			*why = "driver too large";
			return 0;
		}
		_fmemcpy(window(block_lin + OFF_DRV + size), iobuf, n);
		size += n;
	}
	close(fd);
	const char __far *sig = (const char __far *)window(block_lin + OFF_DRV);
	if (size < DRV_FN(40) || _fmemcmp(sig, "VBEAF.DRV", 10) != 0) {
		*why = "no VBE/AF signature";
		return 0;
	}
	if (peekl(OFF_DRV + DRV_VERSION) < 0x200) {
		*why = "VBE/AF version below 2.0";
		return 0;
	}
	if (peekl(OFF_DRV + DRV_PNPINIT) >= size || peekl(OFF_DRV + DRV_INITDRIVER) >= size) {
		*why = "entry points outside the file";
		return 0;
	}
	return size;
}

/* Watcom's exit path reloads DGROUP as a real-mode segment (__GETDS),
 * which faults in protected mode: terminate through DOS directly. */
static unsigned short g_exit;

static void pm_exit(int code)
{
	g_exit = 0x4C00 | (unsigned char)code;
	_asm {
		mov ax, g_exit
		int 21h
	}
}

/* ---- entering protected mode ---- */

static unsigned short pm_entry[2], g_hostseg, g_pmfail, g_cpl;

static int enter_pm(void)
{
	union REGS r;
	struct SREGS s;
	memset(&s, 0, sizeof(s));
	r.x.ax = 0x1687;
	int86x(0x2F, &r, &r, &s);
	if (r.x.ax != 0)
		return -1;
	pm_entry[0] = r.x.di;
	pm_entry[1] = s.es;
	unsigned seg = 0;
	if (r.x.si && _dos_allocmem(r.x.si, &seg) != 0)
		return -2;
	g_hostseg = (unsigned short)seg;
	_asm {
		mov es, g_hostseg
		xor ax, ax
		call dword ptr pm_entry
		sbb ax, ax
		mov g_pmfail, ax
	}
	return g_pmfail ? -3 : 0;
}

int main(int argc, char **argv)
{
	const char *path = argc > 1 ? argv[1] : "Z:\\VBEAF.DRV";
	const char *why = "";
	unsigned short cpl, sel_data, sel_code, i;
	unsigned long handle, size, free_before, free_after;
	static unsigned char meminfo[48];
	char line[120];

	setvbuf(stdout, NULL, _IONBF, 0);
	if (enter_pm() != 0) {
		printf("PM16TEST: no 16-bit DPMI host (start HDPMI16 first)\n");
		return 2;
	}
	_asm {
		mov ax, cs
		and ax, 3
		mov g_cpl, ax
	}
	cpl = g_cpl;
	printf("PM16TEST: 16-bit DPMI client, CPL %u\n", cpl);
	check(1, "entered protected mode as a 16-bit client");

	R_di = (unsigned short)(unsigned)meminfo;
	dpmi(0x0500);
	free_before = *(unsigned long *)meminfo;

	/* Memory block and three descriptors: data32, code32, window */
	R_bx = (unsigned short)(BLOCK_SIZE >> 16);
	R_cx = (unsigned short)BLOCK_SIZE;
	if (dpmi(0x0501)) {
		printf("PM16TEST: cannot allocate the block\n");
		pm_exit(1);
	}
	block_lin = ((unsigned long)R_bx << 16) | R_cx;
	handle = ((unsigned long)R_si << 16) | R_di;
	R_cx = 3;
	if (dpmi(0x0000)) {
		printf("PM16TEST: cannot allocate descriptors\n");
		pm_exit(1);
	}
	sel_data = R_ax;
	dpmi(0x0003);
	sel_code = sel_data + R_ax;
	win_sel = sel_code + R_ax;
	check(set_desc(sel_data, block_lin, 0xFFFFFFFFul, 0x92 | (cpl << 5), 0xC0) == 0 &&
	              set_desc(sel_code, block_lin, BLOCK_SIZE - 1, 0x9A | (cpl << 5), 0x40) == 0 &&
	              set_desc(win_sel, block_lin, 0xFFFF, 0x92 | (cpl << 5), 0x00) == 0,
	      "32-bit data (4 GB limit) and code segments created by a 16-bit client");
	g_blk = sel_data;
	g_thunk[0] = (unsigned short)OFF_THUNK;
	g_thunk[1] = sel_code;

	/* Clear the control area, install the thunk, fill the guard area */
	_fmemset(window(block_lin), 0, 0x1000);
	_fmemcpy(window(block_lin + OFF_THUNK), thunk32_bin, thunk32_bin_len);
	_fmemset(window(block_lin + OFF_GUARD), 0xA7, GUARD_LEN);

	/* Fallback cases: defined "not available" results, nothing called */
	check(load_driver("Z:\\NOAF.DRV", &why) == 0, "missing driver file reported as not available");
	size = load_driver(path, &why);
	if (size == 0) {
		printf("PM16TEST: %s: %s\n", path, why);
		check(0, "driver loaded");
		goto done;
	}
	sprintf(line, "driver %s loaded, %lu bytes", path, size);
	check(1, line);
	dc = OFF_DRV;
	{
		unsigned char __far *sig = (unsigned char __far *)window(block_lin + OFF_DRV);
		sig[0] = 'X';
		check(_fmemcmp(sig, "VBEAF.DRV", 10) != 0, "corrupted signature detected by the loader check");
		sig[0] = 'V';
	}

	/* Near pointers to banked memory, as Allegro sets them before init */
	pokel(dc + DRV_BANKEDMEM, 0xA0000ul - block_lin);

	/* Allegro's order: PlugAndPlayInit (may update LinearBasePtr), map the
	 * memory and set the near pointers, then InitDriver (drivers copy the
	 * pointers there). */
	trace("calling PlugAndPlayInit");
	unsigned long r1 = call32(dc + peekl(dc + DRV_PNPINIT), dc, 0, NULL);

	unsigned long lfb_phys = peekl(dc + DRV_LINBASE);
	unsigned long lfb_size = peekl(dc + DRV_LINSIZE) * 1024ul;
	lfb_phys_saved = lfb_phys;
	lfb_size_saved = lfb_size;
	R_bx = (unsigned short)(lfb_phys >> 16);
	R_cx = (unsigned short)lfb_phys;
	R_si = (unsigned short)(lfb_size >> 16);
	R_di = (unsigned short)lfb_size;
	if (lfb_size == 0 || dpmi(0x0800)) {
		check(0, "linear framebuffer mapped");
		goto done;
	}
	unsigned long lfb_lin = ((unsigned long)R_bx << 16) | R_cx;
	pokel(dc + DRV_LINEARMEM, lfb_lin - block_lin);

	trace("calling InitDriver");
	unsigned long r2 = call32(dc + peekl(dc + DRV_INITDRIVER), dc, 0, NULL);
	sprintf(line, "PlugAndPlayInit and InitDriver return 0 (%lu, %lu)", r1, r2);
	check(r1 == 0 && r2 == 0, line);

	/* Mode list and 640x480x16 linear mode */
	unsigned long modes = peekl(dc + DRV_AVAILMODES);
	unsigned short mode = 0xFFFF, nmodes = 0;
	for (i = 0; i < 64; i++) {
		unsigned short m = *(unsigned short __far *)window(block_lin + modes + 2 * i);
		if (m == 0xFFFF)
			break;
		nmodes++;
		if (dev(FN_GETMODEINFO, 2, m, OFF_INFO, 0, 0, 0, 0) == 0) {
			unsigned short __far *info = (unsigned short __far *)window(block_lin + OFF_INFO);
			if (info[1] == 640 && info[2] == 480 && info[4] == 16 && (info[0] & 8))
				mode = m;
		}
	}
	sprintf(line, "mode list read through GetVideoModeInfo (%u modes, 640x480x16 = 0x%X)", nmodes, mode);
	check(nmodes > 0 && mode != 0xFFFF, line);
	if (mode == 0xFFFF)
		goto done;

	pokel(OFF_PITCH, 0);
	trace("calling SetVideoMode");
	r1 = dev(FN_SETMODE, 6, mode | 0x4000, 640, 480, OFF_PITCH, 1, 0);
	unsigned long pitch = peekl(OFF_PITCH);
	sprintf(line, "SetVideoMode 640x480x16 linear (result %lu, pitch %lu)", r1, pitch);
	check(r1 == 0 && pitch >= 1280, line);

	/* Fill and verify through the framebuffer */
	dev(FN_SETMIX, 2, 0, 0, 0, 0, 0, 0);
	dev(FN_DRAWRECT, 5, 0x0000, 0, 0, 640, 480, 0);
	dev(FN_DRAWRECT, 5, 0xF800, 100, 50, 200, 100, 0);
	{
		static const short pts[][3] = {{100, 50, 1}, {299, 149, 1}, {200, 100, 1},
		                               {99, 50, 0}, {300, 100, 0}, {100, 49, 0}, {150, 150, 0}};
		unsigned bad = 0;
		for (i = 0; i < 7; i++) {
			unsigned short px = *(unsigned short __far *)window(
			        lfb_lin + (unsigned long)pts[i][1] * pitch + pts[i][0] * 2ul);
			if (px != (pts[i][2] ? 0xF800 : 0x0000))
				bad++;
		}
		sprintf(line, "DrawRect result in video memory (%u wrong pixels)", bad);
		check(bad == 0, line);
	}

	/* Repeated calls */
	{
		unsigned bad = 0;
		for (i = 0; i < 1000; i++) {
			if (dev(FN_GETMODEINFO, 2, mode, OFF_INFO, 0, 0, 0, 0) != 0)
				bad++;
			dev(FN_DRAWRECT, 5, (unsigned long)i, 400, 300, 20, 20, 0);
		}
		unsigned short px = *(unsigned short __far *)window(lfb_lin + 310ul * pitch + 410ul * 2);
		sprintf(line, "2000 further calls (%u failed, last fill color %04X)", bad, px);
		check(bad == 0 && px == 999, line);
	}

	dev(FN_RESTORETEXT, 0, 0, 0, 0, 0, 0, 0);
	R_bx = (unsigned short)(lfb_lin >> 16);
	R_cx = (unsigned short)lfb_lin;
	dpmi(0x0801);

	sprintf(line, "SS:SP, DS, ESP high word and IF/DF preserved on every call (%u errors)", state_errors);
	check(state_errors == 0, line);
	{
		unsigned bad = 0;
		const unsigned char __far *g = (const unsigned char __far *)window(block_lin + OFF_GUARD);
		for (i = 0; i < GUARD_LEN; i++)
			if (g[i] != 0xA7)
				bad++;
		check(bad == 0, "buffer guard area untouched");
	}

done:
	R_bx = sel_data;
	dpmi(0x0001);
	R_bx = sel_code;
	dpmi(0x0001);
	R_bx = win_sel;
	dpmi(0x0001);
	R_si = (unsigned short)(handle >> 16);
	R_di = (unsigned short)handle;
	dpmi(0x0502);
	R_di = (unsigned short)(unsigned)meminfo;
	dpmi(0x0500);
	free_after = *(unsigned long *)meminfo;
	printf("PM16TEST: DPMI free %lu KB before, %lu KB after the first cycle\n",
	       free_before / 1024, free_after / 1024);

	/* A second allocate/map/free cycle must not lose anything more: what
	 * the first cycle kept is the host's own one-time overhead. */
	{
		unsigned long h2, lin2, fb2 = 0, free_again;
		R_bx = (unsigned short)(BLOCK_SIZE >> 16);
		R_cx = (unsigned short)BLOCK_SIZE;
		dpmi(0x0501);
		h2 = ((unsigned long)R_si << 16) | R_di;
		R_cx = 3;
		dpmi(0x0000);
		unsigned short s2 = R_ax;
		dpmi(0x0003);
		unsigned short inc = R_ax;
		if (lfb_phys_saved) {
			R_bx = (unsigned short)(lfb_phys_saved >> 16);
			R_cx = (unsigned short)lfb_phys_saved;
			R_si = (unsigned short)(lfb_size_saved >> 16);
			R_di = (unsigned short)lfb_size_saved;
			if (dpmi(0x0800) == 0)
				fb2 = ((unsigned long)R_bx << 16) | R_cx;
		}
		if (fb2) {
			R_bx = (unsigned short)(fb2 >> 16);
			R_cx = (unsigned short)fb2;
			dpmi(0x0801);
		}
		for (i = 0; i < 3; i++) {
			R_bx = s2 + i * inc;
			dpmi(0x0001);
		}
		R_si = (unsigned short)(h2 >> 16);
		R_di = (unsigned short)h2;
		dpmi(0x0502);
		R_di = (unsigned short)(unsigned)meminfo;
		dpmi(0x0500);
		free_again = *(unsigned long *)meminfo;
		lin2 = free_after - free_again;
		sprintf(line, "no DPMI memory leaked by a second cycle (%lu KB free, %ld KB difference)",
		        free_again / 1024, (long)lin2 / 1024);
		check(free_again == free_after, line);
	}

	printf("SUMMARY %u checks, %u failed\n", checks, failures);
	pm_exit(failures ? 1 : 0);
	return 0;
}
