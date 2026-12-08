/*
 * alafcmp: VBE/AF pixel comparison client (DJGPP + Allegro 4.2).
 *
 * Draws the same deterministic sequence through Allegro's VBE/AF driver at
 * 640x480 in 8, 16 and 32 bpp, and dumps the visible screen to CMPxx.RAW
 * (raw pixels, row by row). Run it once with the BaseBox driver and once
 * with the FreeBE/AF stub driver, then compare the dumps on the host with
 * tests/vbeaf/cmpdump.py. CMPCAPS.TXT records gfx_capabilities per depth,
 * so a difference in which functions Allegro used shows up as well.
 *
 * The sequence uses only operations that map to VBE/AF functions when the
 * driver reports them: rectfill (DrawRect), hline (DrawScan), line
 * (DrawLine), blit within video memory (BitBlt), blit from memory
 * (BitBltSys), masked_blit/draw_sprite (SrcTransBlt, SrcTransBltSys) and
 * textout_ex (PutMonoImage), plus XOR mode and clipping.
 *
 * Usage: alafcmp [8|16|32 ...]   (default: all three)
 */

#include <allegro.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define W 640
#define H 480

static FILE* caps_file;

/* A deterministic colour from a small index, valid at every depth. */
static int col(int i)
{
	static const unsigned char rgb[][3] = {
	        {0, 0, 0},       {255, 255, 255}, {255, 0, 0},     {0, 255, 0},
	        {0, 0, 255},     {255, 255, 0},   {255, 0, 255},   {0, 255, 255},
	        {128, 64, 32},   {32, 128, 64},   {64, 32, 128},   {200, 100, 50},
	        {50, 200, 100},  {100, 50, 200},  {16, 16, 16},    {240, 240, 240}};
	i &= 15;
	return makecol(rgb[i][0], rgb[i][1], rgb[i][2]);
}

static void fills_and_lines(void)
{
	int i;

	/* Rectangles, including ones crossing every screen edge */
	rectfill(screen, 10, 10, 90, 60, col(2));
	rectfill(screen, -20, 70, 30, 90, col(3));
	rectfill(screen, W - 30, 70, W + 20, 90, col(4));
	rectfill(screen, 100, -10, 120, 5, col(5));
	rectfill(screen, 130, H - 5, 150, H + 10, col(6));
	rectfill(screen, 60, 40, 60, 40, col(7)); /* single pixel */

	/* Horizontal lines, both directions and clipped */
	hline(screen, 10, 100, 200, col(8));
	hline(screen, 200, 102, 10, col(9));
	hline(screen, -50, 104, 50, col(10));
	hline(screen, W - 50, 106, W + 50, col(11));

	/* Lines in all octants from a common centre, some leaving the screen */
	for (i = 0; i < 16; ++i) {
		static const int dx[16] = {60, 60, 30, 0, -30, -60, -60, -60,
		                           -60, -60, -30, 0, 30, 60, 60, 60};
		static const int dy[16] = {0, 30, 60, 60, 60, 30, 0, -30,
		                           -60, -60, -60, -60, -60, -30, 0, 30};
		line(screen, 300, 200, 300 + dx[i] * (i + 2) / 3,
		     200 + dy[i] * (i + 2) / 3, col(i));
	}
	line(screen, -100, 150, 700, 170, col(12));
	line(screen, 500, -50, 520, 600, col(13));
	line(screen, 400, 300, 400, 300, col(14)); /* point */

	/* XOR mode over existing pixels */
	xor_mode(TRUE);
	rectfill(screen, 50, 20, 150, 80, col(15));
	hline(screen, 0, 50, W - 1, col(1));
	line(screen, 0, 0, W - 1, H - 1, col(5));
	xor_mode(FALSE);

	/* A clip rectangle on the screen */
	set_clip_rect(screen, 200, 250, 300, 330);
	rectfill(screen, 150, 230, 350, 350, col(9));
	line(screen, 150, 230, 350, 350, col(2));
	line(screen, 350, 230, 150, 350, col(3));
	hline(screen, 100, 290, 500, col(4));
	set_clip_rect(screen, 0, 0, W - 1, H - 1);
}

static void blits_sprites_and_text(BITMAP* page)
{
	BITMAP* mem;
	BITMAP* spr;
	BITMAP* vspr;
	int x, y;

	/* Memory image with a gradient, blitted to the screen (BitBltSys) */
	mem = create_bitmap(64, 48);
	for (y = 0; y < 48; ++y) {
		for (x = 0; x < 64; ++x) {
			putpixel(mem, x, y, col((x / 8 + y / 6) & 15));
		}
	}
	blit(mem, page, 0, 0, 20, 360, 64, 48);
	blit(mem, page, 10, 5, -20, 420, 64, 48);   /* clipped left and bottom */
	blit(mem, page, 0, 0, W - 40, 380, 64, 48); /* clipped right */

	/* Blits within video memory, overlapping in each direction (BitBlt) */
	blit(page, page, 20, 360, 30, 365, 64, 48);
	blit(page, page, 30, 365, 25, 362, 64, 48);
	blit(page, page, 0, 0, 450, 250, 120, 80);
	blit(page, page, 455, 255, 450, 250, 100, 60);

	/* Sprites with transparent pixels, from memory and video memory */
	spr = create_bitmap(24, 24);
	clear_to_color(spr, bitmap_mask_color(spr));
	circlefill(spr, 12, 12, 10, col(6));
	rectfill(spr, 8, 8, 15, 15, col(1));
	vspr = create_video_bitmap(24, 24);
	if (vspr) {
		blit(spr, vspr, 0, 0, 0, 0, 24, 24);
	}
	draw_sprite(page, spr, 120, 360);
	draw_sprite(page, spr, -8, 300);  /* clipped */
	masked_blit(spr, page, 4, 4, 160, 360, 20, 20);
	if (vspr) {
		draw_sprite(page, vspr, 200, 360);
		masked_blit(vspr, page, 0, 0, W - 10, 400, 24, 24); /* clipped */
	}

	/* Text: transparent and solid background, clipped at the edges */
	textout_ex(page, font, "VBE/AF pixel reference", 250, 400, col(1), -1);
	textout_ex(page, font, "solid background", 250, 412, col(5), col(4));
	textout_ex(page, font, "clipped left", -20, 430, col(7), -1);
	textout_ex(page, font, "clipped right", W - 50, 430, col(3), col(0));
	textout_ex(page, font, "clipped bottom", 300, H - 4, col(2), -1);

	if (vspr) {
		destroy_bitmap(vspr);
	}
	destroy_bitmap(spr);
	destroy_bitmap(mem);
}

static int run(int depth)
{
	char name[16];
	BITMAP* page;
	FILE* f;
	int y, bpp;

	set_color_depth(depth);
	if (set_gfx_mode(GFX_VBEAF, W, H, 0, 2 * H + 100) != 0) {
		fprintf(caps_file, "%d bpp: set_gfx_mode failed: %s\n", depth,
		        allegro_error);
		return 0;
	}
	fprintf(caps_file, "%d bpp: %s, caps %08X\n", depth, gfx_driver->desc,
	        gfx_capabilities);

	/* Reserve the visible page so that video bitmaps lie below it */
	page = create_video_bitmap(W, H);
	if (depth == 8) {
		/* A fixed palette, independent of the default one */
		PALETTE pal;
		int i;
		for (i = 0; i < 256; ++i) {
			pal[i].r = (i * 7) & 63;
			pal[i].g = (i * 13) & 63;
			pal[i].b = (i * 29) & 63;
		}
		set_palette(pal);
	}
	clear_to_color(screen, col(14));
	fills_and_lines();
	blits_sprites_and_text(screen);

	/* Dump the visible screen */
	bpp = (depth + 7) / 8;
	sprintf(name, "CMP%02d.RAW", depth);
	f = fopen(name, "wb");
	if (f) {
		unsigned char row[W * 4];
		for (y = 0; y < H; ++y) {
			int x;
			for (x = 0; x < W; ++x) {
				const unsigned int c = (unsigned int)getpixel(screen, x, y);
				memcpy(row + x * bpp, &c, (size_t)bpp);
			}
			fwrite(row, (size_t)bpp, W, f);
		}
		fclose(f);
	}
	if (page) {
		destroy_bitmap(page);
	}
	set_gfx_mode(GFX_TEXT, 0, 0, 0, 0);
	return f != NULL;
}

int main(int argc, char** argv)
{
	int i, ok = 1;

	if (allegro_init() != 0) {
		printf("allegro_init failed\n");
		return 1;
	}
	install_keyboard();
	caps_file = fopen("CMPCAPS.TXT", "w");
	if (!caps_file) {
		printf("cannot write CMPCAPS.TXT\n");
		return 1;
	}
	if (argc < 2) {
		ok &= run(8);
		ok &= run(16);
		ok &= run(32);
	} else {
		for (i = 1; i < argc; ++i) {
			ok &= run(atoi(argv[i]));
		}
	}
	fclose(caps_file);
	printf("%s\n", ok ? "dumps written" : "some depths failed, see CMPCAPS.TXT");
	return ok ? 0 : 1;
}
