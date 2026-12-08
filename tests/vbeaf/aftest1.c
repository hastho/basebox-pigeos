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
	void* SetDisplayStart;
	void* SetActiveBuffer;
	void* SetVisibleBuffer;
	void* GetDisplayStartStatus;
	void* EnableStereoMode;
	void* SetPaletteData;
	void* SetGammaCorrectData;
	void* SetBank;
	void* SetCursor;
	void* SetCursorPos;
	void* SetCursorColor;
	void* ShowCursor;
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
	void* DrawScan;
	void* DrawPattScan;
	void* DrawColorPattScan;
	void* DrawScanList;
	void* DrawPattScanList;
	void* DrawColorPattScanList;
	DrawRect_t DrawRect;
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

int main(int argc, char** argv)
{
	AF_DRIVER* dc;
	unsigned char* fb;
	int expect_accel = !(argc > 1 && strcmp(argv[1], "noaccel") == 0);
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
	check(dc->DrawScan == NULL && dc->DrawScanList == NULL,
	      "unimplemented functions stay null");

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
