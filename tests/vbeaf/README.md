# VBE/AF guest-side tests

`aftest1.c` is a 32-bit DOS test client for BaseBox's built-in VBE/AF driver
(issues #2 and #9). It loads `VBEAF.DRV` the way Allegro 4.2 does
(`VBEAF_PATH`, then `C:\VBEAF.DRV`), calls `PlugAndPlayInit` and `InitDriver`,
lists the modes, and at 8, 16 and 32 bpp sets a mode, draws with `DrawRect`
and checks the result by reading video memory back through the linear
framebuffer. The M2 part (#11) covers virtual screens and off-screen memory,
multiple buffers, `BitBlt`, `BitBltSys`, `DrawScan`, `DrawLine` and the
mode sets and arguments that must be rejected. It prints one `PASS`/`FAIL`
line per check and a summary; the exit code is the number of failed checks.

## Build

With OpenWatcom (DOS/4GW target):

    wcl386 -bt=dos -l=dos4g -zq -fe=aftest1.exe aftest1.c

Copy `aftest1.exe` and `dos4gw.exe` (from OpenWatcom's `binw`) into a
directory that BaseBox mounts as `C:`.

## Run

```ini
[dosbox]
machine = svga_s3

[vbeaf]
enabled = true
# accel2d = false   -> run "aftest1 noaccel"
# trace = true      -> every VBE/AF call is logged

[autoexec]
mount c /path/to/testdir
c:
aftest1 > c:\aftest1.txt
exit
```

Expected: `SUMMARY 70 checks, 0 failed` (M1 and M2 checks, including a
DPMI selector with a small limit to test the DS check of `BitBltSys`).

# Allegro 4.2 client test

`alaftest.c` runs the same scenario through an unmodified Allegro 4.2.3.1
(`GFX_VBEAF`): mode list, `set_gfx_mode` at 8, 16 and 32 bpp, the reported
`gfx_capabilities` (`GFX_HW_FILL`, `GFX_HW_FILL_XOR`), `rectfill` checked
with `getpixel`, screenshots `RECT08/16/32.BMP`, and 50 mode cycles. For
M2 it sets a virtual screen, creates two pages and an image as video
bitmaps, and checks `blit` from memory and within video memory (also
overlapping), `hline`, `line`, `show_video_bitmap` and the reported
`GFX_HW_VRAM_BLIT`, `GFX_HW_MEM_BLIT`, `GFX_HW_HLINE` and `GFX_HW_LINE`
(screenshots `VID08/16/32.BMP`).
`alaftest noaccel` (with `accel2d = false`) expects Allegro to refuse every
mode with "Hardware acceleration not available". Allegro's own
`tests/afinfo.c` is a useful companion: it prints the driver header and
mode list as Allegro sees them.

## Toolchain

- DJGPP cross-compiler, e.g. GCC 12.2.0 from
  https://github.com/andrewwutw/build-djgpp (`./build-djgpp.sh 12.2.0`;
  build the final DXE-tools step without `-j`).
- Allegro 4.2.3.1, `all4231.zip` from
  https://sourceforge.net/projects/alleg/files/allegro/4.2.3.1/.
- CWSDPMI r7 (`cwsdpmi.exe` runs clients at ring 3, `cwsdpr0.exe` at
  ring 0; both pass).

Allegro's DJGPP makefile calls plain `gcc`/`ar`, so put a directory of
symlinks (`gcc -> i586-pc-msdosdjgpp-gcc`, ...) first in `PATH`. Copies of
the compiler (as in `i586-pc-msdosdjgpp/bin`) do not work, because GCC
finds `cc1` relative to its real path.

Two changes are needed for 2009 sources with GCC 12:

1. Compile everything (library and programs) with
   `-fgnu89-inline -fcommon`; Allegro's headers rely on GNU89 `extern
   inline` and on common symbols.
2. In `src/misc/vbeafex.c`, mark `saved_ds` as used; it is only read from
   inline assembly, so GCC 12 drops it and the link fails:

       static unsigned short saved_ds __attribute__((used)) = 0;

Build:

    ./fix.sh djgpp
    mkdir -p obj/djgpp/alleg
    CROSSCOMPILE=1 DJDIR=<djgpp>/i586-pc-msdosdjgpp NATIVEPATH="$PATH" \
      TARGET_OPTS="-O2 -funroll-loops -ffast-math -fgnu89-inline -fcommon" \
      make lib
    gcc -O2 -fgnu89-inline -fcommon -I<allegro>/include \
      -o alaftest.exe alaftest.c <allegro>/lib/djgpp/liballeg.a

## Run

Copy `alaftest.exe` and `cwsdpmi.exe` to `C:`. Do not leave a copy of
`VBEAF.DRV` there: Allegro looks in the program directory before
`VBEAF_PATH`, so a stale copy would hide `Z:\VBEAF.DRV`.

Expected: `SUMMARY 38 checks, 0 failed` (and `4 checks` for `noaccel`).
