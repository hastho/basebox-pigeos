/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  aftest1 - VBE/AF M1 test client for BaseBox (issue #9).
 *
 *  Loads VBEAF.DRV the way Allegro 4.2 does (VBEAF_PATH, then C:\), checks
 *  the header, calls PlugAndPlayInit and InitDriver, lists the modes, and
 *  for 8, 16 and 32 bpp sets a mode, draws with DrawRect and verifies the
 *  result by reading video memory back through the linear framebuffer.
 *
 *  Build (OpenWatcom, 32-bit DOS/4GW):
 *      wcl386 -bt=dos -l=dos4g -zq -fe=aftest1.exe aftest1.c
 *
 *  Output: one line per check, "PASS"/"FAIL", and a summary; the exit code
 *  is the number of failed checks.
 */

#include <dos.h>
#include <i86.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#pragma pack(1)

typedef struct {
	unsigned short Attributes;
	unsigned short XResolution;
	unsigned short YResolution;
	unsigned short BytesPerScanLine;
	unsigned short BitsPerPixel;
	unsigned short MaxBuffers;
	unsigned char masks[8];
	unsigned short MaxBytesPerScanLine;
	unsigned short MaxScanLineWidth;
	unsigned short LinBytesPerScanLine;
	unsigned char BnkMaxBuffers;
	unsigned char LinMaxBuffers;
	unsigned char linmasks[8];
	unsigned long MaxPixelClock;
	unsigned long VideoCapabilities;
	unsigned short scale[4];
	unsigned char reserved[76];
} AF_MODE_INFO;

typedef struct AF_DRIVER AF_DRIVER;

typedef long(__cdecl* GetVideoModeInfo_t)(AF_DRIVER*, short, AF_MODE_INFO*);
typedef long(__cdecl* SetVideoMode_t)(AF_DRIVER*, short, long, long, long*, int, void*);
typedef void(__cdecl* RestoreTextMode_t)(AF_DRIVER*);
typedef void(__cdecl* SetMix_t)(AF_DRIVER*, long, long);
typedef void(__cdecl* SetClipRect_t)(AF_DRIVER*, long, long, long, long);
typedef void(__cdecl* DrawRect_t)(AF_DRIVER*, unsigned long, long, long, long, long);
typedef void(__cdecl* DrawScan_t)(AF_DRIVER*, long, long, long, long);
typedef void(__cdecl* DrawLine_t)(AF_DRIVER*, unsigned long, long, long, long, long);
typedef void(__cdecl* SetBuffer_t)(AF_DRIVER*, long);
typedef void(__cdecl* SetVisibleBuffer_t)(AF_DRIVER*, long, long);
typedef void(__cdecl* SetDisplayStart_t)(AF_DRIVER*, long, long, long);
typedef void(__cdecl* BitBlt_t)(AF_DRIVER*, long, long, long, long, long, long, long);
typedef void(__cdecl* BitBltSys_t)(AF_DRIVER*, void*, long, long, long, long, long, long, long, long);
typedef struct AF_CURSOR {
	unsigned char xorMask[32][4];
	unsigned char andMask[32][4];
	unsigned long hotx;
	unsigned long hoty;
} AF_CURSOR;
typedef void(__cdecl* SetCursor_t)(AF_DRIVER*, AF_CURSOR*);
typedef void(__cdecl* SetCursorPos_t)(AF_DRIVER*, long, long);
typedef void(__cdecl* SetCursorColor_t)(AF_DRIVER*, unsigned char, unsigned char, unsigned char);
typedef void(__cdecl* ShowCursor_t)(AF_DRIVER*, long);
typedef void(__cdecl* PutMonoImage_t)(AF_DRIVER*, long, long, long, long, long, long, long, long, long, void*);
typedef void(__cdecl* SrcTransBlt_t)(AF_DRIVER*, long, long, long, long, long, long, long, unsigned long);
typedef void(__cdecl* SrcTransBltSys_t)(AF_DRIVER*, void*, long, long, long, long, long, long, long, long, unsigned long);

struct AF_DRIVER {
	char Signature[12];
	unsigned long Version;
	unsigned long DriverRev;
	char OemVendorName[80];
	char OemCopyright[80];
	unsigned short* AvailableModes;
	unsigned long TotalMemory;
	unsigned long Attributes;
	unsigned long BankSize;
	unsigned long BankedBasePtr;
	unsigned long LinearSize;
	unsigned long LinearBasePtr;
	unsigned long LinearGranularity;
	unsigned short* IOPortsTable;
	unsigned long IOMemoryBase[4];
	unsigned long IOMemoryLen[4];
	unsigned long LinearStridePad;
	unsigned short PCIIDs[4];
	unsigned long Checksum;
	unsigned long res2[6];
	void* IOMemMaps[4];
	void* BankedMem;
	void* LinearMem;
	unsigned long res3[5];
	unsigned long BufferEndX;
	unsigned long BufferEndY;
	unsigned long OriginOffset;
	unsigned long OffscreenOffset;
	unsigned long OffscreenStartY;
	unsigned long OffscreenEndY;
	unsigned long res4[10];
	unsigned long SetBank32Len;
	void* SetBank32;
	void* Int86;
	void* CallRealMode;
	unsigned long InitDriver;
	void* af10Funcs[40];
	unsigned long PlugAndPlayInit;
	void* OemExt;
	void* SupplementalExt;
	/* device functions (first 34 of 72) */
	GetVideoModeInfo_t GetVideoModeInfo;
	SetVideoMode_t SetVideoMode;
	RestoreTextMode_t RestoreTextMode;
	void* GetClosestPixelClock;
	void* SaveRestoreState;
	SetDisplayStart_t SetDisplayStart;
	SetBuffer_t SetActiveBuffer;
	SetVisibleBuffer_t SetVisibleBuffer;
	void* GetDisplayStartStatus;
	void* EnableStereoMode;
	void* SetPaletteData;
	void* SetGammaCorrectData;
	void* SetBank;
	SetCursor_t SetCursor;
	SetCursorPos_t SetCursorPos;
	SetCursorColor_t SetCursorColor;
	ShowCursor_t ShowCursor;
	void* WaitTillIdle;
	void* EnableDirectAccess;
	void* DisableDirectAccess;
	SetMix_t SetMix;
	void* Set8x8MonoPattern;
	void* Set8x8ColorPattern;
	void* Use8x8ColorPattern;
	void* SetLineStipple;
	void* SetLineStippleCount;
	SetClipRect_t SetClipRect;
	DrawScan_t DrawScan;
	void* DrawPattScan;
	void* DrawColorPattScan;
	void* DrawScanList;
	void* DrawPattScanList;
	void* DrawColorPattScanList;
	DrawRect_t DrawRect;
	void* DrawPattRect;
	void* DrawColorPattRect;
	DrawLine_t DrawLine;
	void* DrawStippleLine;
	void* DrawTrap;
	void* DrawTri;
	void* DrawQuad;
	PutMonoImage_t PutMonoImage;
	void* PutMonoImageLin;
	void* PutMonoImageBM;
	BitBlt_t BitBlt;
	BitBltSys_t BitBltSys;
	void* BitBltLin;
	void* BitBltBM;
	SrcTransBlt_t SrcTransBlt;
	SrcTransBltSys_t SrcTransBltSys;
	void* SrcTransBltLin;
};

#pragma pack()

/* Same convention as Allegro's Watcom build: proc in ESI, driver in EBX. */
long call_entry(void* proc, AF_DRIVER* dc);
#pragma aux call_entry = "call esi" parm[esi][ebx] value[eax] modify[ecx edx edi];

static int failures = 0;
static int checks   = 0;

static void check(int ok, const char* what)
{
	++checks;
	if (!ok) {
		++failures;
	}
	printf("%s %s\n", ok ? "PASS" : "FAIL", what);
}

static AF_DRIVER* load_driver(void)
{
	char path[256];
	const char* dir = getenv("VBEAF_PATH");
	FILE* f         = NULL;
	long size;
	AF_DRIVER* dc;

	if (dir) {
		strcpy(path, dir);
		if (path[0] && path[strlen(path) - 1] != '\\') {
			strcat(path, "\\");
		}
		strcat(path, "VBEAF.DRV");
		f = fopen(path, "rb");
	}
	if (!f) {
		strcpy(path, "C:\\VBEAF.DRV");
		f = fopen(path, "rb");
	}
	if (!f) {
		return NULL;
	}
	fseek(f, 0, SEEK_END);
	size = ftell(f);
	fseek(f, 0, SEEK_SET);
	dc = (AF_DRIVER*)malloc(size);
	if (!dc || fread(dc, 1, size, f) != (size_t)size) {
		fclose(f);
		return NULL;
	}
	fclose(f);
	printf("INFO driver %s, %ld bytes\n", path, size);
	return dc;
}

/* DPMI 0800h: map physical memory, returns a linear (= near) address. */
static unsigned char* map_physical(unsigned long phys, unsigned long size)
{
	union REGS r;
	memset(&r, 0, sizeof(r));
	r.w.ax = 0x0800;
	r.w.bx = (unsigned short)(phys >> 16);
	r.w.cx = (unsigned short)(phys & 0xffff);
	r.w.si = (unsigned short)(size >> 16);
	r.w.di = (unsigned short)(size & 0xffff);
	int386(0x31, &r, &r);
	if (r.w.cflag) {
		return NULL;
	}
	return (unsigned char*)(((unsigned long)r.w.bx << 16) | r.w.cx);
}

static unsigned long get_pixel(const unsigned char* fb, int pitch, int bpp,
                               int x, int y)
{
	const unsigned char* p = fb + (long)y * pitch + (long)x * (bpp / 8);
	switch (bpp) {
	case 8: return p[0];
	case 16: return *(const unsigned short*)p;
	default: return *(const unsigned long*)p;
	}
}

static int find_mode(AF_DRIVER* dc, int w, int h, int bpp, AF_MODE_INFO* info)
{
	unsigned short* m;
	for (m = dc->AvailableModes; *m != 0xffff; ++m) {
		if (dc->GetVideoModeInfo(dc, (short)*m, info) == 0 &&
		    info->XResolution == w && info->YResolution == h &&
		    info->BitsPerPixel == bpp) {
			return *m;
		}
	}
	return -1;
}

static void test_depth(AF_DRIVER* dc, unsigned char* fb, int bpp, int expect_accel)
{
	AF_MODE_INFO info;
	char what[128];
	long pitch = 0;
	int mode   = find_mode(dc, 640, 480, bpp, &info);
	unsigned long color = (bpp == 8) ? 0x5a : (bpp == 16) ? 0xf81f : 0x00ff8040UL;
	unsigned long mask  = (bpp == 8) ? 0xff : (bpp == 16) ? 0xffff : 0xffffffffUL;
	AF_DRIVER fake;

	sprintf(what, "%d bpp: 640x480 mode present", bpp);
	check(mode >= 0, what);
	if (mode < 0) {
		return;
	}
	sprintf(what, "%d bpp: acceleration flag %s", bpp, expect_accel ? "set" : "clear");
	check(((info.Attributes & 16) != 0) == expect_accel, what);
	sprintf(what, "%d bpp: linear framebuffer flag set", bpp);
	check((info.Attributes & 8) != 0, what);

	sprintf(what, "%d bpp: SetVideoMode(0x%x | linear)", bpp, mode);
	check(dc->SetVideoMode(dc, (short)(mode | 0x4000), 640, 480, &pitch, 1, NULL) == 0, what);
	sprintf(what, "%d bpp: pitch %ld == LinBytesPerScanLine %u", bpp, pitch,
	        info.LinBytesPerScanLine);
	check(pitch == info.LinBytesPerScanLine, what);

	/* Replace fill */
	dc->SetMix(dc, 0, 0);
	dc->DrawRect(dc, color, 100, 50, 200, 100);
	sprintf(what, "%d bpp: DrawRect fills inside", bpp);
	check(get_pixel(fb, pitch, bpp, 100, 50) == (color & mask) &&
	              get_pixel(fb, pitch, bpp, 299, 149) == (color & mask),
	      what);
	sprintf(what, "%d bpp: DrawRect leaves outside untouched", bpp);
	check(get_pixel(fb, pitch, bpp, 99, 50) == 0 &&
	              get_pixel(fb, pitch, bpp, 300, 50) == 0 &&
	              get_pixel(fb, pitch, bpp, 100, 150) == 0,
	      what);

	/* XOR fill over part of it */
	dc->SetMix(dc, 3, 0);
	dc->DrawRect(dc, color, 100, 50, 10, 10);
	sprintf(what, "%d bpp: XOR mix", bpp);
	check(get_pixel(fb, pitch, bpp, 100, 50) == 0 &&
	              get_pixel(fb, pitch, bpp, 110, 50) == (color & mask),
	      what);
	dc->SetMix(dc, 0, 0);

	/* Clip rectangle */
	dc->SetClipRect(dc, 400, 300, 409, 309);
	dc->DrawRect(dc, color, 390, 290, 100, 100);
	sprintf(what, "%d bpp: clip rectangle honoured", bpp);
	check(get_pixel(fb, pitch, bpp, 400, 300) == (color & mask) &&
	              get_pixel(fb, pitch, bpp, 409, 309) == (color & mask) &&
	              get_pixel(fb, pitch, bpp, 399, 300) == 0 &&
	              get_pixel(fb, pitch, bpp, 410, 309) == 0,
	      what);
	dc->SetClipRect(dc, 0, 0, 639, 479);

	/* Out-of-range and degenerate arguments must not write */
	dc->DrawRect(dc, color, 700, 500, 50, 50);
	dc->DrawRect(dc, color, 0, 470, 0, 10);
	dc->DrawRect(dc, color, -2000000000, -2000000000, 10, 10);
	sprintf(what, "%d bpp: out-of-range DrawRect writes nothing", bpp);
	check(get_pixel(fb, pitch, bpp, 0, 470) == 0 &&
	              get_pixel(fb, pitch, bpp, 639, 479) == 0,
	      what);

	/* A foreign driver structure must be rejected */
	memcpy(&fake, dc, sizeof(fake));
	dc->DrawRect(&fake, color, 0, 0, 10, 10);
	sprintf(what, "%d bpp: foreign driver structure rejected", bpp);
	check(get_pixel(fb, pitch, bpp, 0, 0) == 0, what);

	dc->RestoreTextMode(dc);
}


/* DS access for the DS-limit test. */
unsigned short get_ds(void);
#pragma aux get_ds = "mov ax, ds" value[ax];
void load_ds(unsigned short sel);
#pragma aux load_ds = "mov ds, ax" parm[ax];

/* DPMI 000Ah/0008h: a copy of DS (base 0) with the given limit. */
static unsigned short limited_ds(unsigned long limit)
{
	union REGS r;
	unsigned short sel;
	memset(&r, 0, sizeof(r));
	r.w.ax = 0x000a;
	r.w.bx = get_ds();
	int386(0x31, &r, &r);
	if (r.w.cflag) {
		return 0;
	}
	sel    = r.w.ax;
	r.w.ax = 0x0008;
	r.w.bx = sel;
	r.w.cx = (unsigned short)(limit >> 16);
	r.w.dx = (unsigned short)(limit & 0xffff);
	int386(0x31, &r, &r);
	return r.w.cflag ? 0 : sel;
}

static void free_selector(unsigned short sel)
{
	union REGS r;
	memset(&r, 0, sizeof(r));
	r.w.ax = 0x0001;
	r.w.bx = sel;
	int386(0x31, &r, &r);
}

static unsigned char m2_src[16 * 8];

/* M2: virtual screen, buffers, off-screen memory, blits, scans, lines. */
static void test_m2(AF_DRIVER* dc, unsigned char* fb)
{
	AF_MODE_INFO info;
	char what[160];
	long pitch = 0;
	unsigned long lines;
	int mode = find_mode(dc, 640, 480, 8, &info);
	int x, y, ok;

	check(mode >= 0, "M2: 640x480 8 bpp mode present");
	if (mode < 0) {
		return;
	}
	lines = dc->TotalMemory * 1024UL / 640;
	check((info.Attributes & 3) == 3, "M2: virtual scroll and multi-buffer attributes");
	sprintf(what, "M2: MaxBuffers %u == %lu", info.MaxBuffers, lines / 480);
	check(info.MaxBuffers == lines / 480, what);

	/* Virtual screen with off-screen memory below it */
	check(dc->SetVideoMode(dc, (short)(mode | 0x4000 | 0x1000), 640, 1000,
	                       &pitch, 1, NULL) == 0,
	      "M2: SetVideoMode with virtual 640x1000");
	sprintf(what, "M2: BufferEndY %lu, off-screen %lu..%lu at %lu", dc->BufferEndY,
	        dc->OffscreenStartY, dc->OffscreenEndY, dc->OffscreenOffset);
	check(dc->BufferEndY == 999 && dc->OffscreenStartY == 1000 &&
	              dc->OffscreenEndY == lines - 1 && dc->OffscreenOffset == 640UL * 1000,
	      what);
	dc->SetClipRect(dc, 0, 0, 639, (long)lines - 1);

	dc->DrawRect(dc, 0x21, 5, (long)lines - 10, 16, 8);
	check(fb[(lines - 10) * 640 + 5] == 0x21 && fb[(lines - 3) * 640 + 20] == 0x21,
	      "M2: DrawRect into off-screen memory");
	dc->BitBlt(dc, 5, (long)lines - 10, 16, 8, 100, 100, 0);
	check(fb[100 * 640 + 100] == 0x21 && fb[107 * 640 + 115] == 0x21 &&
	              fb[108 * 640 + 100] == 0 && fb[100 * 640 + 116] == 0,
	      "M2: BitBlt off-screen to screen");

	for (x = 0; x < 16; ++x) {
		fb[200 * 640 + x] = (unsigned char)(x + 1);
	}
	dc->BitBlt(dc, 0, 200, 16, 1, 1, 200, 0);
	ok = fb[200 * 640] == 1;
	for (x = 0; x < 16; ++x) {
		if (fb[200 * 640 + 1 + x] != x + 1) {
			ok = 0;
		}
	}
	check(ok, "M2: overlapping BitBlt");

	for (y = 0; y < 8; ++y) {
		for (x = 0; x < 16; ++x) {
			m2_src[y * 16 + x] = (unsigned char)(0x40 + y * 16 + x);
		}
	}
	dc->BitBltSys(dc, m2_src, 16, 2, 1, 4, 3, 300, 300, 0);
	check(fb[300 * 640 + 300] == m2_src[1 * 16 + 2] &&
	              fb[302 * 640 + 303] == m2_src[3 * 16 + 5] &&
	              fb[303 * 640 + 300] == 0 && fb[300 * 640 + 304] == 0,
	      "M2: BitBltSys");

	dc->BitBltSys(dc, m2_src, -16, 0, 0, 4, 4, 400, 300, 0);
	dc->BitBltSys(dc, m2_src, 16, 0, 0, 4, 4, 400, 300, 9);
	dc->BitBlt(dc, 0, (long)lines - 2, 4, 4, 400, 300, 0);
	dc->BitBlt(dc, 0, 0, 4, 4, 400, 300, 9);
	check(fb[300 * 640 + 400] == 0 && fb[301 * 640 + 401] == 0,
	      "M2: invalid blits write nothing");

	{
		/* The limit covers this program's data, but not past m2_src. */
		unsigned long top = (unsigned long)m2_src + sizeof(m2_src);
		unsigned long dcend = (unsigned long)dc + sizeof(*dc);
		unsigned long limit = ((top > dcend ? top : dcend) + 0x1000) | 0xfff;
		unsigned short old  = get_ds();
		unsigned short sel  = limited_ds(limit);
		check(sel != 0, "M2: DPMI data selector with a small limit");
		if (sel) {
			load_ds(sel);
			dc->BitBltSys(dc, (void*)(limit + 1 - 16), 16, 0, 0, 4, 4, 500, 300, 0);
			dc->BitBltSys(dc, m2_src, 16, 0, 0, 4, 4, 510, 300, 0);
			load_ds(old);
			free_selector(sel);
			check(fb[300 * 640 + 500] == 0 && fb[303 * 640 + 503] == 0,
			      "M2: BitBltSys source past the DS limit rejected");
			check(fb[300 * 640 + 510] == m2_src[0],
			      "M2: BitBltSys works within the DS limit");
		}
	}

	dc->DrawScan(dc, 0x44, 10, 20, 30);
	check(fb[10 * 640 + 20] == 0x44 && fb[10 * 640 + 29] == 0x44 &&
	              fb[10 * 640 + 30] == 0 && fb[10 * 640 + 19] == 0,
	      "M2: DrawScan, end exclusive");
	dc->DrawLine(dc, 0x55, 50L << 16, 60L << 16, 60L << 16, 65L << 16);
	check(fb[60 * 640 + 50] == 0x55 && fb[65 * 640 + 60] == 0x55,
	      "M2: DrawLine endpoints");

	/* Two buffers */
	check(dc->SetVideoMode(dc, (short)(mode | 0x4000), 640, 480, &pitch, 2, NULL) == 0,
	      "M2: SetVideoMode with two buffers");
	check(dc->BufferEndY == 479 && dc->OriginOffset == 0 && dc->OffscreenStartY == 960,
	      "M2: buffer 0 fields");
	dc->SetActiveBuffer(dc, 1);
	sprintf(what, "M2: SetActiveBuffer(1): origin %lu, off-screen %lu..%lu",
	        dc->OriginOffset, dc->OffscreenStartY, dc->OffscreenEndY);
	check(dc->OriginOffset == 640UL * 480 && dc->OffscreenStartY == 480 &&
	              dc->OffscreenEndY == lines - 1 - 480,
	      what);
	dc->DrawRect(dc, 0x33, 0, 0, 2, 2);
	check(fb[480 * 640] == 0x33 && fb[0] == 0, "M2: drawing goes to the active buffer");
	dc->SetActiveBuffer(dc, 2);
	check(dc->OriginOffset == 640UL * 480, "M2: invalid buffer index rejected");
	dc->SetVisibleBuffer(dc, 1, 0);
	dc->SetDisplayStart(dc, 0, 0, 0);
	dc->SetActiveBuffer(dc, 0);

	/* Mode sets that must fail */
	check(dc->SetVideoMode(dc, (short)(mode | 0x4000 | 0x1000), 800, 480, &pitch, 1, NULL) != 0,
	      "M2: wide virtual screen rejected");
	check(dc->SetVideoMode(dc, (short)(mode | 0x4000 | 0x1000), 640, (long)lines + 1,
	                       &pitch, 1, NULL) != 0,
	      "M2: virtual height beyond video memory rejected");
	check(dc->SetVideoMode(dc, (short)(mode | 0x4000), 640, 480, &pitch,
	                       info.MaxBuffers + 1, NULL) != 0,
	      "M2: too many buffers rejected");
	check(dc->SetVideoMode(dc, (short)(mode | 0x4000), 640, 480, &pitch, 0, NULL) != 0,
	      "M2: zero buffers rejected");
	dc->RestoreTextMode(dc);
}

/* 4 rows of 16 pixels, 2 bytes per row, most significant bit first */
static unsigned char m3_glyph[8] = {0xf0, 0x0f, 0x81, 0x81, 0xff, 0x00, 0x00, 0xff};
static unsigned char m3_src[8 * 2];

/* M3: PutMonoImage and transparent blits. */
static void test_m3(AF_DRIVER* dc, unsigned char* fb)
{
	AF_MODE_INFO info;
	long pitch = 0;
	int mode   = find_mode(dc, 640, 480, 8, &info);
	int x;

	if (mode < 0 ||
	    dc->SetVideoMode(dc, (short)(mode | 0x4000), 640, 480, &pitch, 1, NULL) != 0) {
		check(0, "M3: set 640x480 8 bpp");
		return;
	}

	/* Text with a transparent background */
	dc->SetMix(dc, 0, 0);
	dc->DrawRect(dc, 0x10, 0, 0, 64, 16);
	dc->SetMix(dc, 0, 4);
	dc->PutMonoImage(dc, 0x77, 0x22, 8, 2, 2, 0, 0, 16, 4, m3_glyph);
	check(fb[2 * 640 + 8] == 0x77 && fb[2 * 640 + 11] == 0x77 &&
	              fb[2 * 640 + 12] == 0x10 && fb[2 * 640 + 20] == 0x77 &&
	              fb[2 * 640 + 23] == 0x77 && fb[2 * 640 + 24] == 0x10,
	      "M3: PutMonoImage, transparent background");

	/* Solid background, starting at bit 4 of rows 1 and 2 */
	dc->SetMix(dc, 0, 0);
	dc->PutMonoImage(dc, 0x77, 0x22, 30, 8, 2, 4, 1, 8, 2, m3_glyph);
	check(fb[8 * 640 + 30] == 0x22 && fb[8 * 640 + 33] == 0x77 &&
	              fb[8 * 640 + 34] == 0x77 && fb[8 * 640 + 35] == 0x22 &&
	              fb[9 * 640 + 30] == 0x77 && fb[9 * 640 + 34] == 0x22 &&
	              fb[8 * 640 + 38] == 0x10,
	      "M3: PutMonoImage, solid background and source offset");

	/* srcX + width beyond byteWidth: rejected */
	dc->PutMonoImage(dc, 0x77, 0x22, 100, 2, 1, 4, 0, 8, 1, m3_glyph);
	check(fb[2 * 640 + 100] == 0 && fb[2 * 640 + 104] == 0,
	      "M3: PutMonoImage wider than byteWidth rejected");

	/* An invalid mix leaves the previous mixes in place */
	dc->SetMix(dc, 0, 9);
	dc->PutMonoImage(dc, 0x77, 0x22, 110, 2, 2, 0, 0, 16, 1, m3_glyph);
	check(fb[2 * 640 + 110] == 0x77 && fb[2 * 640 + 114] == 0x22,
	      "M3: invalid SetMix keeps the previous mixes");

	/* Transparent blits */
	for (x = 0; x < 8; ++x) {
		m3_src[x]     = (unsigned char)((x & 1) ? 0x55 : 0x00);
		m3_src[8 + x] = 0x66;
	}
	dc->BitBltSys(dc, m3_src, 8, 0, 0, 8, 2, 200, 0, 0);
	dc->DrawRect(dc, 0x10, 200, 10, 8, 2);
	dc->SrcTransBlt(dc, 200, 0, 8, 2, 200, 10, 0, 0x00);
	check(fb[10 * 640 + 200] == 0x10 && fb[10 * 640 + 201] == 0x55 &&
	              fb[11 * 640 + 200] == 0x66,
	      "M3: SrcTransBlt skips the transparent colour");
	dc->DrawRect(dc, 0x10, 220, 10, 8, 2);
	dc->SrcTransBltSys(dc, m3_src, 8, 0, 0, 8, 2, 220, 10, 0, 0x55);
	check(fb[10 * 640 + 220] == 0x00 && fb[10 * 640 + 221] == 0x10 &&
	              fb[11 * 640 + 221] == 0x66,
	      "M3: SrcTransBltSys skips the transparent colour");
	dc->SrcTransBlt(dc, 200, 0, 8, 2, 240, 10, 7, 0x00);
	check(fb[10 * 640 + 241] == 0, "M3: SrcTransBlt with an invalid mix rejected");

	{
		unsigned long top   = (unsigned long)m3_src + sizeof(m3_src);
		unsigned long gtop  = (unsigned long)m3_glyph + sizeof(m3_glyph);
		unsigned long dcend = (unsigned long)dc + sizeof(*dc);
		unsigned long limit;
		unsigned short old = get_ds();
		unsigned short sel;
		if (gtop > top) {
			top = gtop;
		}
		if (dcend > top) {
			top = dcend;
		}
		limit = (top + 0x1000) | 0xfff;
		sel   = limited_ds(limit);
		if (sel) {
			load_ds(sel);
			/* Row 0 is the last byte inside the limit, row 1 is past it. */
			dc->PutMonoImage(dc, 0x77, 0x22, 300, 2, 1, 0, 0, 8, 2, (void*)limit);
			dc->SrcTransBltSys(dc, (void*)(limit + 1 - 8), 8, 0, 0, 8, 2, 320, 2, 0, 0x99);
			load_ds(old);
			free_selector(sel);
		}
		check(sel != 0 && fb[2 * 640 + 300] == 0 && fb[3 * 640 + 300] == 0,
		      "M3: PutMonoImage image past the DS limit rejected");
		check(sel != 0 && fb[2 * 640 + 320] == 0 && fb[3 * 640 + 320] == 0,
		      "M3: SrcTransBltSys source past the DS limit rejected");
	}
	dc->RestoreTextMode(dc);
}

/* Simple checksum of the visible 640x480 screen at the given depth. */
static unsigned long screen_sum(const unsigned char* fb, int bpp)
{
	unsigned long sum = 0;
	unsigned long i, n = 640UL * 480UL * (unsigned long)(bpp / 8);
	for (i = 0; i < n; ++i) {
		sum = sum * 31 + fb[i];
	}
	return sum;
}

static AF_CURSOR m4_cursor;

/* M4: hardware cursor. The pattern is in the KB after the memory the
 * driver reports (TotalMemory); A = NOT and, B = xor, 4 bytes per 16
 * pixels (A, A, B, B), 16 bytes per row. */
static void test_m4(AF_DRIVER* dc, unsigned char* fb, int expect_cursor)
{
	static const int depths[3] = {8, 16, 32};
	unsigned char* pattern = fb + dc->TotalMemory * 1024UL;
	AF_MODE_INFO info;
	long pitch = 0;
	int d, i, all_bit = 1, mode;
	unsigned long before;
	char what[100];

	if (!expect_cursor) {
		check(dc->SetCursor == NULL && dc->SetCursorPos == NULL &&
		              dc->SetCursorColor == NULL && dc->ShowCursor == NULL,
		      "M4: hwcursor=false leaves the cursor functions null");
		for (i = 0; dc->AvailableModes[i] != 0xffff; ++i) {
			if (dc->GetVideoModeInfo(dc, (short)dc->AvailableModes[i], &info) == 0 &&
			    (info.Attributes & 64)) {
				all_bit = 0;
			}
		}
		check(all_bit, "M4: hwcursor=false clears attribute bit 64");
		return;
	}
	check(dc->SetCursor && dc->SetCursorPos && dc->SetCursorColor && dc->ShowCursor,
	      "M4 functions relocated");
	for (i = 0; dc->AvailableModes[i] != 0xffff; ++i) {
		if (dc->GetVideoModeInfo(dc, (short)dc->AvailableModes[i], &info) != 0 ||
		    !(info.Attributes & 64)) {
			all_bit = 0;
		}
	}
	check(all_bit, "M4: attribute bit 64 (hardware cursor) in every mode");

	/* Row 0: pixel 0 foreground, 1 background, 2 inverted, 3 transparent;
	   row 31, pixel 31 foreground. */
	memset(&m4_cursor, 0, sizeof(m4_cursor));
	m4_cursor.andMask[0][0]  = 0xc0;
	m4_cursor.xorMask[0][0]  = 0xa0;
	m4_cursor.andMask[31][3] = 0x01;
	m4_cursor.xorMask[31][3] = 0x01;
	m4_cursor.hotx           = 3;
	m4_cursor.hoty           = 4;

	for (d = 0; d < 3; ++d) {
		mode = find_mode(dc, 640, 480, depths[d], &info);
		if (mode < 0 ||
		    dc->SetVideoMode(dc, (short)(mode | 0x4000), 640, 480, &pitch, 1, NULL) != 0) {
			sprintf(what, "M4: set 640x480 %d bpp", depths[d]);
			check(0, what);
			continue;
		}
		dc->SetMix(dc, 0, 0);
		dc->DrawRect(dc, 0x5a5a5a5aUL, 0, 0, 640, 480);
		dc->DrawRect(dc, 0x12345678UL, 100, 100, 50, 50);
		before = screen_sum(fb, depths[d]);

		dc->SetCursor(dc, &m4_cursor);
		dc->SetCursorColor(dc, 255, 128, 0);
		dc->SetCursorPos(dc, 120, 120);
		dc->ShowCursor(dc, 1);
		sprintf(what, "M4: %d bpp: pattern written after the reported memory", depths[d]);
		check(pattern[0] == 0x3f && pattern[2] == 0xa0 && pattern[1] == 0xff &&
		              pattern[3] == 0x00 && pattern[4] == 0xff && pattern[6] == 0x00 &&
		              pattern[31 * 16 + 5] == 0xfe && pattern[31 * 16 + 7] == 0x01 &&
		              pattern[8] == 0xff && pattern[10] == 0x00 &&
		              pattern[63 * 16 + 15] == 0x00 && pattern[63 * 16 + 13] == 0xff,
		      what);

		/* Moves across all edges, hide and show: no pixel changes */
		dc->SetCursorPos(dc, 0, 0);
		dc->SetCursorPos(dc, -10, -20);
		dc->SetCursorPos(dc, 639, 479);
		dc->SetCursorPos(dc, 700, 500);
		dc->SetCursorPos(dc, 320, 240);
		dc->ShowCursor(dc, 0);
		dc->ShowCursor(dc, 1);
		sprintf(what, "M4: %d bpp: cursor calls leave framebuffer pixels unchanged",
		        depths[d]);
		check(screen_sum(fb, depths[d]) == before, what);
		dc->ShowCursor(dc, 0);
	}

	/* Invalid hotspot: rejected, the pattern stays */
	m4_cursor.andMask[0][0] = 0xff;
	m4_cursor.hotx          = 32;
	dc->SetCursor(dc, &m4_cursor);
	dc->ShowCursor(dc, 1);
	check(pattern[0] == 0x3f, "M4: hotspot outside 32x32 rejected");
	m4_cursor.hotx = 0;

	/* AF_CURSOR past the DS limit: rejected, the pattern stays */
	{
		unsigned long top   = (unsigned long)&m4_cursor + sizeof(m4_cursor);
		unsigned long dcend = (unsigned long)dc + sizeof(*dc);
		unsigned long limit;
		unsigned short old = get_ds();
		unsigned short sel;
		if (dcend > top) {
			top = dcend;
		}
		limit = (top + 0x1000) | 0xfff;
		sel   = limited_ds(limit);
		if (sel) {
			load_ds(sel);
			dc->SetCursor(dc, (AF_CURSOR*)(limit - 100));
			load_ds(old);
			free_selector(sel);
		}
		check(sel != 0 && pattern[0] == 0x3f, "M4: AF_CURSOR past the DS limit rejected");
	}
	dc->ShowCursor(dc, 0);
	dc->RestoreTextMode(dc);
}

int main(int argc, char** argv)
{
	AF_DRIVER* dc;
	unsigned char* fb;
	int expect_accel  = !(argc > 1 && strcmp(argv[1], "noaccel") == 0);
	int expect_cursor = !(argc > 1 && strcmp(argv[1], "nocursor") == 0);
	int i, ok;
	long pitch;
	AF_MODE_INFO info;

	dc = load_driver();
	check(dc != NULL, "driver found and loaded");
	if (!dc) {
		goto done;
	}
	check(strcmp(dc->Signature, "VBEAF.DRV") == 0, "signature VBEAF.DRV");
	check(dc->Version >= 0x200, "version >= 0x200");
	printf("INFO vendor '%s', %lu KB, LFB %08lx\n", dc->OemVendorName,
	       dc->TotalMemory, dc->LinearBasePtr);

	check(call_entry((char*)dc + dc->PlugAndPlayInit, dc) == 0, "PlugAndPlayInit returns 0");
	check(call_entry((char*)dc + dc->InitDriver, dc) == 0, "InitDriver returns 0");
	check(dc->GetVideoModeInfo && dc->SetVideoMode && dc->RestoreTextMode &&
	              dc->SetMix && dc->SetClipRect && dc->DrawRect,
	      "M1 functions relocated");
	check(dc->DrawPattScan == NULL && dc->DrawScanList == NULL &&
	              dc->PutMonoImageLin == NULL && dc->BitBltLin == NULL &&
	              dc->SrcTransBltLin == NULL,
	      "unimplemented functions stay null");
	check(dc->DrawScan && dc->DrawLine && dc->BitBlt && dc->BitBltSys,
	      "M2 functions relocated");
	check(dc->PutMonoImage && dc->SrcTransBlt && dc->SrcTransBltSys,
	      "M3 functions relocated");

	for (i = 0; dc->AvailableModes[i] != 0xffff; ++i) {
		if (dc->GetVideoModeInfo(dc, (short)dc->AvailableModes[i], &info) == 0) {
			printf("INFO mode %03x %4ux%-4u %2u bpp attr %04x pitch %u\n",
			       dc->AvailableModes[i], info.XResolution,
			       info.YResolution, info.BitsPerPixel,
			       info.Attributes, info.LinBytesPerScanLine);
		}
	}
	check(i > 0, "mode list not empty");
	check(dc->GetVideoModeInfo(dc, 0x7ff, &info) != 0, "unknown mode rejected");
	check(dc->SetVideoMode(dc, 0x7ff | 0x4000, 640, 480, &pitch, 1, NULL) != 0,
	      "SetVideoMode of unknown mode fails");

	fb = map_physical(dc->LinearBasePtr, dc->LinearSize * 1024);
	check(fb != NULL, "linear framebuffer mapped");
	if (!fb) {
		goto done;
	}

	test_depth(dc, fb, 8, expect_accel);
	test_depth(dc, fb, 16, expect_accel);
	test_depth(dc, fb, 32, expect_accel);
	test_m2(dc, fb);
	test_m3(dc, fb);
	test_m4(dc, fb, expect_cursor);

	/* Repeated mode set / text mode cycles */
	ok = 1;
	for (i = 0; i < 50 && ok; ++i) {
		ok = dc->SetVideoMode(dc, (short)(0x111 | 0x4000), 640, 480, &pitch, 1, NULL) == 0;
		dc->RestoreTextMode(dc);
	}
	check(ok, "50 mode set / text mode cycles");

done:
	printf("SUMMARY %d checks, %d failed\n", checks, failures);
	return failures;
}
