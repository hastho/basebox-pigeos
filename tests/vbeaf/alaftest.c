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
		/* GFX_HW_CURSOR is only set once a cursor is shown (test_cursor) */
		sprintf(what, "%d bpp: GFX_HW_CURSOR not set before show_mouse", depth);
		check((caps & GFX_HW_CURSOR) == 0, what);
		sprintf(what, "%d bpp: rectfill result correct (%s)", depth, file);
		check(ok, what);
	}
}


/* M2: video bitmaps in a virtual screen, page flipping, blits within video
 * memory and from memory, hline and line. */
static int pattern_color(int depth, int x, int y)
{
	if (depth == 8) {
		return 1 + (x * 3 + y * 7) % 254;
	}
	return makecol((x * 8) & 255, (y * 8) & 255, 128);
}

static void test_video_bitmaps(int depth)
{
	char what[160];
	char file[16];
	PALETTE pal;
	BITMAP *page0, *page1, *vimage, *image;
	int caps, x, y, ok, c1, c2, flip;

	set_color_depth(depth);
	if (set_gfx_mode(GFX_VBEAF, 640, 480, 0, 2 * 480 + 100) != 0) {
		char err[ALLEGRO_ERROR_SIZE];
		strcpy(err, allegro_error);
		sprintf(what, "%d bpp: set_gfx_mode with virtual 640x1060: %s", depth, err);
		check(0, what);
		return;
	}
	caps = gfx_capabilities;
	get_palette(pal);

	page0  = create_video_bitmap(640, 480);
	page1  = create_video_bitmap(640, 480);
	vimage = create_video_bitmap(64, 32);
	image  = create_bitmap(64, 32);
	if (!page0 || !page1 || !vimage || !image) {
		set_gfx_mode(GFX_TEXT, 0, 0, 0, 0);
		sprintf(what, "%d bpp: create two pages and an image in video memory", depth);
		check(0, what);
		return;
	}
	for (y = 0; y < 32; ++y) {
		for (x = 0; x < 64; ++x) {
			putpixel(image, x, y, pattern_color(depth, x, y));
		}
	}
	c1 = makecol(255, 255, 0);
	c2 = makecol(0, 255, 255);

	blit(image, vimage, 0, 0, 0, 0, 64, 32); /* BitBltSys */
	clear_to_color(page1, 0);
	blit(vimage, page1, 0, 0, 10, 20, 64, 32); /* BitBlt */
	hline(page1, 5, 100, 104, c1);              /* DrawScan */
	line(page1, 200, 200, 260, 230, c2);        /* DrawLine */
	flip = show_video_bitmap(page1);

	ok = 1;
	for (y = 0; y < 32 && ok; ++y) {
		for (x = 0; x < 64 && ok; ++x) {
			ok = getpixel(page1, 10 + x, 20 + y) == getpixel(image, x, y);
		}
	}
	{
		int line_ok = getpixel(page1, 200, 200) == c2 &&
		              getpixel(page1, 260, 230) == c2;
		int hline_ok = getpixel(page1, 5, 100) == c1 &&
		               getpixel(page1, 104, 100) == c1 &&
		               getpixel(page1, 4, 100) == 0 &&
		               getpixel(page1, 105, 100) == 0;
		int overlap_ok = 1;

		/* overlapping copy within the page: 2 right, 1 down */
		blit(page1, page1, 10, 20, 12, 21, 64, 32);
		for (y = 0; y < 32 && overlap_ok; ++y) {
			for (x = 0; x < 64 && overlap_ok; ++x) {
				overlap_ok = getpixel(page1, 12 + x, 21 + y) ==
				             getpixel(image, x, y);
			}
		}

		sprintf(file, "VID%02d.BMP", depth);
		save_bitmap(file, page1, pal);
		show_video_bitmap(page0);

		destroy_bitmap(image);
		destroy_bitmap(vimage);
		destroy_bitmap(page1);
		destroy_bitmap(page0);
		set_gfx_mode(GFX_TEXT, 0, 0, 0, 0);

		printf("INFO %d bpp virtual gfx_capabilities: %08x\n", depth, caps);
		sprintf(what, "%d bpp: GFX_HW_VRAM_BLIT and GFX_HW_MEM_BLIT reported", depth);
		check((caps & GFX_HW_VRAM_BLIT) && (caps & GFX_HW_MEM_BLIT), what);
		sprintf(what, "%d bpp: GFX_HW_HLINE and GFX_HW_LINE reported", depth);
		check((caps & GFX_HW_HLINE) && (caps & GFX_HW_LINE), what);
		sprintf(what, "%d bpp: show_video_bitmap flips", depth);
		check(flip == 0, what);
		sprintf(what, "%d bpp: blit memory -> video -> page correct", depth);
		check(ok, what);
		sprintf(what, "%d bpp: overlapping blit within video memory (%s)", depth, file);
		check(overlap_ok, what);
		sprintf(what, "%d bpp: hline end inclusive, nothing beyond", depth);
		check(hline_ok, what);
		sprintf(what, "%d bpp: line endpoints", depth);
		check(line_ok, what);
	}
}

/* M3: sprites and masked blits (transparent blits) and text (mono images).
 * Text is compared with the same text drawn by Allegro's software renderer
 * into a memory bitmap. */
static int same_area(BITMAP* a, int ax, int ay, BITMAP* b, int bx, int by,
                     int w, int h)
{
	int x, y;
	for (y = 0; y < h; ++y) {
		for (x = 0; x < w; ++x) {
			if (getpixel(a, ax + x, ay + y) != getpixel(b, bx + x, by + y)) {
				return 0;
			}
		}
	}
	return 1;
}

static void test_sprites_and_text(int depth)
{
	char what[160];
	char file[16];
	PALETTE pal;
	BITMAP *page, *spr, *vspr, *ref;
	int caps, blue, red, white, black, i;
	int sprite_ok[4];
	int text_transparent, text_solid;
	static const char* sprite_how[4] = {"draw_sprite from memory",
	                                    "draw_sprite from video memory",
	                                    "masked_blit from memory",
	                                    "masked_blit from video memory"};

	set_color_depth(depth);
	if (set_gfx_mode(GFX_VBEAF, 640, 480, 0, 2 * 480 + 100) != 0) {
		char err[ALLEGRO_ERROR_SIZE];
		strcpy(err, allegro_error);
		sprintf(what, "%d bpp: set_gfx_mode for sprites and text: %s", depth, err);
		check(0, what);
		return;
	}
	caps = gfx_capabilities;
	get_palette(pal);
	blue  = makecol(0, 0, 255);
	red   = makecol(255, 0, 0);
	white = makecol(255, 255, 255);
	black = makecol(0, 0, 0);

	/* Allegro hands out video bitmaps from the whole screen surface, the
	 * visible part included: reserve the visible page first, so that the
	 * sprite in video memory lies below it. */
	page = create_video_bitmap(640, 480);
	spr  = create_bitmap(16, 16);
	vspr = create_video_bitmap(16, 16);
	ref  = create_bitmap(64, 8);
	if (!page || !spr || !vspr || !ref) {
		set_gfx_mode(GFX_TEXT, 0, 0, 0, 0);
		sprintf(what, "%d bpp: create sprite bitmaps", depth);
		check(0, what);
		return;
	}
	clear_to_color(spr, bitmap_mask_color(spr));
	rectfill(spr, 4, 4, 11, 11, red);
	blit(spr, vspr, 0, 0, 0, 0, 16, 16);

	clear_to_color(screen, blue);
	draw_sprite(screen, spr, 10, 10);
	draw_sprite(screen, vspr, 40, 10);
	masked_blit(spr, screen, 0, 0, 70, 10, 16, 16);
	masked_blit(vspr, screen, 0, 0, 100, 10, 16, 16);
	for (i = 0; i < 4; ++i) {
		const int x0 = 10 + 30 * i;
		sprite_ok[i] = getpixel(screen, x0, 10) == blue &&
		               getpixel(screen, x0 + 3, 13) == blue &&
		               getpixel(screen, x0 + 4, 14) == red &&
		               getpixel(screen, x0 + 11, 21) == red &&
		               getpixel(screen, x0 + 12, 22) == blue;
	}

	/* Text: transparent and solid background, against software output */
	textout_ex(screen, font, "VBE/AF", 200, 40, white, -1);
	textout_ex(screen, font, "VBE/AF", 200, 60, white, black);
	clear_to_color(ref, blue);
	textout_ex(ref, font, "VBE/AF", 0, 0, white, -1);
	text_transparent = same_area(screen, 200, 40, ref, 0, 0, 48, 8);
	clear_to_color(ref, blue);
	textout_ex(ref, font, "VBE/AF", 0, 0, white, black);
	text_solid = same_area(screen, 200, 60, ref, 0, 0, 48, 8);

	sprintf(file, "SPR%02d.BMP", depth);
	save_bitmap(file, screen, pal);

	destroy_bitmap(ref);
	destroy_bitmap(vspr);
	destroy_bitmap(spr);
	destroy_bitmap(page);
	set_gfx_mode(GFX_TEXT, 0, 0, 0, 0);

	sprintf(what, "%d bpp: GFX_HW_VRAM_BLIT_MASKED and GFX_HW_MEM_BLIT_MASKED reported",
	        depth);
	check((caps & GFX_HW_VRAM_BLIT_MASKED) && (caps & GFX_HW_MEM_BLIT_MASKED), what);
	sprintf(what, "%d bpp: GFX_HW_GLYPH reported", depth);
	check((caps & GFX_HW_GLYPH) != 0, what);
	for (i = 0; i < 4; ++i) {
		sprintf(what, "%d bpp: %s", depth, sprite_how[i]);
		check(sprite_ok[i], what);
	}
	sprintf(what, "%d bpp: text, transparent background, matches software (%s)",
	        depth, file);
	check(text_transparent, what);
	sprintf(what, "%d bpp: text, solid background, matches software", depth);
	check(text_solid, what);
}

/* M4: Allegro installs the hardware cursor (GFX_HW_CURSOR) and moving it
 * leaves the screen pixels unchanged; with hwcursor = false it falls back
 * to its software cursor, which draws into the screen. */
static void test_cursor(int depth, int expect_hw)
{
	char what[120];
	int bg, x, y, same = 1, hw;

	set_color_depth(depth);
	if (set_gfx_mode(GFX_VBEAF, 640, 480, 0, 0) != 0) {
		sprintf(what, "%d bpp: set_gfx_mode for the cursor test", depth);
		check(0, what);
		return;
	}
	bg = makecol(0, 64, 128);
	clear_to_color(screen, bg);
	set_mouse_sprite(NULL);
	position_mouse(100, 100);
	show_mouse(screen);
	hw = (gfx_capabilities & GFX_HW_CURSOR) != 0;
	position_mouse(10, 10);
	position_mouse(300, 200);
	rest(50);
	for (y = 0; y < 480 && same; y += 2) {
		for (x = 0; x < 640; x += 2) {
			if (getpixel(screen, x, y) != bg) {
				same = 0;
				break;
			}
		}
	}
	show_mouse(NULL);
	set_gfx_mode(GFX_TEXT, 0, 0, 0, 0);

	if (expect_hw) {
		sprintf(what, "%d bpp: GFX_HW_CURSOR: Allegro uses the hardware cursor", depth);
		check(hw, what);
		sprintf(what, "%d bpp: hardware cursor leaves the screen pixels unchanged", depth);
		check(same, what);
	} else {
		sprintf(what, "%d bpp: hwcursor=false: software cursor (no GFX_HW_CURSOR)", depth);
		check(!hw && !same, what);
	}
}

int main(int argc, char** argv)
{
	int expect_accel  = !(argc > 1 && strcmp(argv[1], "noaccel") == 0);
	int expect_cursor = !(argc > 1 && strcmp(argv[1], "nocursor") == 0);
	int i, ok;

	if (allegro_init() != 0) {
		printf("FAIL allegro_init\n");
		return 1;
	}

	install_timer();
	if (install_mouse() < 0) {
		printf("INFO no mouse driver: cursor tests skipped\n");
	}
	list_modes();
	test_depth(8, expect_accel);
	test_depth(16, expect_accel);
	test_depth(32, expect_accel);

	if (expect_accel) {
		test_video_bitmaps(8);
		test_video_bitmaps(16);
		test_video_bitmaps(32);
		test_sprites_and_text(8);
		test_sprites_and_text(16);
		test_sprites_and_text(32);
		if (mouse_driver && mouse_driver->id != MOUSEDRV_NONE) {
			test_cursor(8, expect_cursor);
			test_cursor(16, expect_cursor);
			test_cursor(32, expect_cursor);
		}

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
