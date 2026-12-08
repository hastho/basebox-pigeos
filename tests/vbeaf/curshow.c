/*
 * curshow: shows Allegro's hardware cursor through VBE/AF at fixed
 * positions, for screenshots of the S3 cursor overlay (DJGPP + Allegro).
 *
 * Usage: curshow <8|16|32> [seconds per position]
 *        curshow <8|16|32> 0      interactive: follow the mouse; Space
 *                                 switches arrow/crosshair, H hides/shows,
 *                                 Esc quits
 *
 * Positions, each held for the given time (default 3 s): Allegro's default
 * arrow over a row of colour bars; then a 32x32 crosshair with its hotspot
 * in the middle, partly off the top-left corner and partly off the
 * bottom-right corner. (Allegro hides the hardware cursor while the hotspot
 * is off screen, so the clipping at the top and left edges is only visible
 * with a hotspot inside the image.) The bottom line says whether Allegro
 * installed the hardware cursor (GFX_HW_CURSOR).
 */

#include <allegro.h>
#include <stdio.h>
#include <stdlib.h>

int main(int argc, char** argv)
{
	int depth = argc > 1 ? atoi(argv[1]) : 16;
	int secs  = argc > 2 ? atoi(argv[2]) : 3;
	/* "vesa": Allegro's VESA 2.0 linear driver instead of VBE/AF, to tell
	   driver problems from others */
	int gfx   = (argc > 3 && argv[3][0] == 'v') ? GFX_VESA2L : GFX_VBEAF;
	BITMAP* cross;
	int i, use_cross = 0, hidden = 0;

	if (allegro_init() != 0) {
		return 1;
	}
	install_timer();
	install_keyboard();
	if (install_mouse() < 0) {
		printf("no mouse driver\n");
		return 1;
	}
	set_color_depth(depth);
	if (set_gfx_mode(gfx, 640, 480, 0, 0) != 0) {
		printf("set_gfx_mode: %s\n", allegro_error);
		return 1;
	}
	clear_to_color(screen, makecol(0, 64, 128));
	for (i = 0; i < 8; ++i) {
		rectfill(screen, 280 + i * 10, 220, 289 + i * 10, 260,
		         makecol((i & 1) * 255, (i & 2) * 127, (i & 4) * 63));
	}
	/* White crosshair with a black outline, hotspot (15,15) */
	cross = create_bitmap(32, 32);
	clear_to_color(cross, bitmap_mask_color(cross));
	rectfill(cross, 13, 0, 17, 31, makecol(0, 0, 0));
	rectfill(cross, 0, 13, 31, 17, makecol(0, 0, 0));
	rectfill(cross, 14, 1, 16, 30, makecol(255, 255, 255));
	rectfill(cross, 1, 14, 30, 16, makecol(255, 255, 255));

	set_mouse_sprite(NULL);
	position_mouse(310, 230);
	show_mouse(screen);
	textprintf_ex(screen, font, 8, 470, makecol(255, 255, 0), makecol(0, 0, 0),
	              "curshow %d bpp, GFX_HW_CURSOR %s", depth,
	              (gfx_capabilities & GFX_HW_CURSOR) ? "yes" : "no");
	if (secs <= 0) {
		/* Interactive: Allegro moves the cursor from the mouse driver */
		for (;;) {
			int k;
			/* Busy-wait instead of readkey(), which yields the CPU
			   (__dpmi_yield); a mouse event during that yield crashes
			   Allegro programs under CWSDPMI in BaseBox, with or
			   without VBE/AF. */
			while (!keypressed()) {
			}
			k = readkey() & 0xff;
			if (k == 27) {
				break;
			}
			if (k == ' ') {
				use_cross = !use_cross;
				show_mouse(NULL);
				set_mouse_sprite(use_cross ? cross : NULL);
				set_mouse_sprite_focus(use_cross ? 15 : 0, use_cross ? 15 : 0);
				if (!hidden) {
					show_mouse(screen);
				}
			} else if (k == 'h' || k == 'H') {
				hidden = !hidden;
				show_mouse(hidden ? NULL : screen);
			}
		}
		show_mouse(NULL);
		set_mouse_sprite(NULL);
		destroy_bitmap(cross);
		set_gfx_mode(GFX_TEXT, 0, 0, 0, 0);
		return 0;
	}
	rest(secs * 1000);

	set_mouse_sprite(cross);
	set_mouse_sprite_focus(15, 15);
	show_mouse(screen);
	position_mouse(5, 8);
	rest(secs * 1000);
	position_mouse(634, 472);
	rest(secs * 1000);
	show_mouse(NULL);
	set_mouse_sprite(NULL);
	destroy_bitmap(cross);
	set_gfx_mode(GFX_TEXT, 0, 0, 0, 0);
	return 0;
}
END_OF_MAIN()
