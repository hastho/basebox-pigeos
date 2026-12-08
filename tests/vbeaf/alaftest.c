/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  alaftest - Allegro 4.2 client test for BaseBox's VBE/AF driver (#9).
 *
 *  Uses Allegro's own VBE/AF graphics driver (GFX_VBEAF), which finds
 *  VBEAF.DRV through allegro.cfg, the program directory, C:\VBEAF.DRV or
 *  VBEAF_PATH. For 8, 16 and 32 bpp it sets 640x480, reports the driver
 *  description and gfx_capabilities, draws with rectfill() and checks the
 *  result with getpixel(), and saves the screen as RECTxx.BMP.
 *
 *  "alaftest noaccel" expects every mode to be refused with
 *  "Hardware acceleration not available" (run with [vbeaf] accel2d=false).
 *
 *  Build (DJGPP cross-compiler with Allegro 4.2 installed):
 *      i586-pc-msdosdjgpp-gcc -O2 -o alaftest.exe alaftest.c -lalleg
 */

#include <allegro.h>
#include <stdio.h>
#include <string.h>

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

static void list_modes(void)
{
	GFX_MODE_LIST* list = get_gfx_mode_list(GFX_VBEAF);
	int i;
	check(list != NULL && list->num_modes > 0, "get_gfx_mode_list(GFX_VBEAF)");
	if (!list) {
		return;
	}
	for (i = 0; i < list->num_modes; ++i) {
		printf("INFO mode %4dx%-4d %2d bpp\n", list->mode[i].width,
		       list->mode[i].height, list->mode[i].bpp);
	}
	destroy_gfx_mode_list(list);
}

static void test_depth(int depth, int expect_accel)
{
	char what[160];
	char file[16];
	PALETTE pal;
	int color, ok;

	set_color_depth(depth);
	ok = (set_gfx_mode(GFX_VBEAF, 640, 480, 0, 0) == 0);

	if (!expect_accel) {
		sprintf(what, "%d bpp: mode refused without acceleration (%s)",
		        depth, ok ? "mode was set" : allegro_error);
		check(!ok && strstr(allegro_error, "acceleration") != NULL, what);
		if (ok) {
			set_gfx_mode(GFX_TEXT, 0, 0, 0, 0);
		}
		return;
	}

	{
		/* Copy the error before set_gfx_mode(GFX_TEXT) can change it. */
		char err[ALLEGRO_ERROR_SIZE];
		strcpy(err, allegro_error);
		sprintf(what, "%d bpp: set_gfx_mode(GFX_VBEAF, 640, 480)%s%s", depth,
		        ok ? "" : ": ", ok ? "" : err);
	}
	check(ok, what);
	if (!ok) {
		return;
	}

	{
		char desc[256];
		int caps = gfx_capabilities;
		strncpy(desc, gfx_driver->desc, sizeof(desc) - 1);
		desc[sizeof(desc) - 1] = 0;

		get_palette(pal);
		color = makecol(255, 64, 32);
		clear_to_color(screen, 0);
		rectfill(screen, 100, 50, 299, 149, color);
		rectfill(screen, 400, 300, 409, 309, color);

		ok = getpixel(screen, 100, 50) == color &&
		     getpixel(screen, 299, 149) == color &&
		     getpixel(screen, 99, 50) == 0 &&
		     getpixel(screen, 300, 149) == 0 &&
		     getpixel(screen, 100, 150) == 0 &&
		     getpixel(screen, 405, 305) == color;

		sprintf(file, "RECT%02d.BMP", depth);
		save_bitmap(file, screen, pal);

		set_gfx_mode(GFX_TEXT, 0, 0, 0, 0);

		printf("INFO %d bpp driver: %s\n", depth, desc);
		printf("INFO %d bpp gfx_capabilities: %08x\n", depth, caps);
		sprintf(what, "%d bpp: GFX_HW_FILL reported", depth);
		check((caps & GFX_HW_FILL) != 0, what);
		sprintf(what, "%d bpp: GFX_HW_FILL_XOR reported", depth);
		check((caps & GFX_HW_FILL_XOR) != 0, what);
		sprintf(what, "%d bpp: no hardware cursor reported (not in M1)", depth);
		check((caps & GFX_HW_CURSOR) == 0, what);
		sprintf(what, "%d bpp: rectfill result correct (%s)", depth, file);
		check(ok, what);
	}
}

int main(int argc, char** argv)
{
	int expect_accel = !(argc > 1 && strcmp(argv[1], "noaccel") == 0);
	int i, ok;

	if (allegro_init() != 0) {
		printf("FAIL allegro_init\n");
		return 1;
	}

	list_modes();
	test_depth(8, expect_accel);
	test_depth(16, expect_accel);
	test_depth(32, expect_accel);

	if (expect_accel) {
		set_color_depth(16);
		ok = 1;
		for (i = 0; i < 50 && ok; ++i) {
			ok = set_gfx_mode(GFX_VBEAF, 640, 480, 0, 0) == 0;
			set_gfx_mode(GFX_TEXT, 0, 0, 0, 0);
		}
		check(ok, "50 set_gfx_mode / GFX_TEXT cycles");
	}

	printf("SUMMARY %d checks, %d failed\n", checks, failures);
	return failures;
}
END_OF_MAIN()
