# VBE/AF guest-side tests

`aftest1.c` is a 32-bit DOS test client for BaseBox's built-in VBE/AF driver
(issues #2 and #9). It loads `VBEAF.DRV` the way Allegro 4.2 does
(`VBEAF_PATH`, then `C:\VBEAF.DRV`), calls `PlugAndPlayInit` and `InitDriver`,
lists the modes, and at 8, 16 and 32 bpp sets a mode, draws with `DrawRect`
and checks the result by reading video memory back through the linear
framebuffer. The M2 part (#11) covers virtual screens and off-screen memory,
multiple buffers, `BitBlt`, `BitBltSys`, `DrawScan`, `DrawLine` and the
mode sets and arguments that must be rejected. The M3 part (#14) covers
`PutMonoImage` (transparent and solid background, source offsets) and the
transparent blits `SrcTransBlt` and `SrcTransBltSys`. It prints one `PASS`/`FAIL`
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

Expected: `SUMMARY 90 checks, 0 failed` (M1 to M4 checks, including a
DPMI selector with a small limit to test the DS checks of `BitBltSys`,
`SrcTransBltSys`, `PutMonoImage` and `SetCursor`). The M4 part (#16) checks
the hardware cursor: functions and attribute bit 64, the S3 overlay pattern
in the KB after the reported memory (`TotalMemory`), unchanged framebuffer
pixels while the cursor moves, and rejected hotspots and pointers. With
`[vbeaf] hwcursor = false`, run `aftest1 nocursor`: expected `82 checks`.

# Allegro 4.2 client test

`alaftest.c` runs the same scenario through an unmodified Allegro 4.2.3.1
(`GFX_VBEAF`): mode list, `set_gfx_mode` at 8, 16 and 32 bpp, the reported
`gfx_capabilities` (`GFX_HW_FILL`, `GFX_HW_FILL_XOR`), `rectfill` checked
with `getpixel`, screenshots `RECT08/16/32.BMP`, and 50 mode cycles. For
M2 it sets a virtual screen, creates two pages and an image as video
bitmaps, and checks `blit` from memory and within video memory (also
overlapping), `hline`, `line`, `show_video_bitmap` and the reported
`GFX_HW_VRAM_BLIT`, `GFX_HW_MEM_BLIT`, `GFX_HW_HLINE` and `GFX_HW_LINE`
(screenshots `VID08/16/32.BMP`). For M3 it draws sprites with `draw_sprite`
and `masked_blit` from memory and from video memory, and text with
`textout_ex` on transparent and solid backgrounds, compared with Allegro's
software rendering of the same text, and checks `GFX_HW_VRAM_BLIT_MASKED`,
`GFX_HW_MEM_BLIT_MASKED` and `GFX_HW_GLYPH` (screenshots `SPR08/16/32.BMP`).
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

For M4 it shows Allegro's mouse cursor at 8, 16 and 32 bpp and checks
`GFX_HW_CURSOR` and unchanged screen pixels; with `[vbeaf] hwcursor =
false`, `alaftest nocursor` checks the fallback to Allegro's software
cursor. The cursor tests need the DOS mouse driver (BaseBox's built-in one
is enough).

Expected: `SUMMARY 68 checks, 0 failed` (`65 checks` for `nocursor`, and
`4 checks` for `noaccel`).

## Cursor display check

`curshow.c` (built like `alaftest`) shows the hardware cursor for
screenshots: `curshow <8|16|32> [seconds]` holds Allegro's arrow over
colour bars, then a 32x32 crosshair (hotspot in the middle) partly off the
top-left and the bottom-right corners. `curshow <depth> 0` is interactive:
the cursor follows the mouse, Space switches arrow/crosshair, H hides and
shows it, Esc quits. The overlay is not in video memory, so check it on the
screen or in a screenshot, not in a framebuffer dump. Allegro hides the
hardware cursor while its hotspot is off screen, so the clipping at the top
and left edges only shows with a hotspot inside the image.

Known problem (#17), not caused by VBE/AF: an Allegro program that yields the
CPU while waiting (`readkey()`, `rest()`; both use `__dpmi_yield`, INT 2Fh
function 1680h through DPMI 0300h) can crash with a General Protection
Fault in `__dpmi_int` if a mouse event arrives during the yield. It
happens under CWSDPMI in BaseBox with Allegro's plain VESA driver and
VBE/AF disabled as well. `curshow` therefore busy-waits for keys;
`curshow <depth> 0 vesa` uses the VESA driver to reproduce it without
VBE/AF.

# Pixel reference: FreeBE/AF stub driver

`alafcmp.c` (DJGPP + Allegro, built like `alaftest`) draws one deterministic
sequence at 640x480 in 8, 16 and 32 bpp through Allegro's VBE/AF driver:
fills, horizontal lines, lines in all octants, XOR mode, a clip rectangle,
blits within and into video memory (overlapping and clipped), sprites with
transparent pixels from memory and video memory, and text with transparent
and solid backgrounds, clipped at the edges. It dumps the visible screen to
`CMP08.RAW`, `CMP16.RAW` and `CMP32.RAW`, and records the driver name and
`gfx_capabilities` per depth in `CMPCAPS.TXT`.

Run it twice, then compare on the host:

1. With BaseBox's driver: `[vbeaf] enabled = true`, no `VBEAF.DRV` in the
   program directory.
2. With the FreeBE/AF stub: `[vbeaf] enabled = false`, the stub's
   `VBEAF.DRV` in the program directory (it runs on top of the emulated
   S3's VESA BIOS).

       python3 cmpdump.py <dumps 1> <dumps 2> [--png <dir>]

Expected: `identical` at all three depths. Both drivers report every
function the sequence uses; the stub additionally reports the pattern fill
functions, which the sequence does not use.

## Building the stub driver

FreeBE/AF 1.2 sources: <https://shawnhargreaves.com/freebe/freebs12.zip>.
Its terms: "Both the driver binaries and sources may be distributed and
modified without restriction." The binary package contains only an
installer, so the stub is built from source with the DJGPP cross compiler.
The 1999 sources need three changes for GCC 12 (keep a copy of the
originals and record them as a patch):

1. `helper.c`: inline assembly lists its input registers as clobbered,
   which GCC 12 rejects ("impossible constraints"). Make those registers
   read-write operands on local variables instead, pass the `"m"` operands
   of `allocate_selector` as variables, and read `%c` arguments with
   `va_arg(ap, int)`.
2. `stub/driver.c`: the top-level `asm` block for `SetBank32` is one string
   literal spanning many lines; quote each line separately and turn the `#`
   comments into C comments.
3. `drvgen.c`: it always links its inputs by calling `ld`, which does not
   exist in DOS. Change `argc > 5` to `argc > 6` so that one object that
   is already linked into a single section is used as it is.

Build (on the host, with the cross tools first in `PATH`):

    CF="-O2 -march=i486 -fomit-frame-pointer -Wall -Wno-attributes -fcommon \
        -fgnu89-inline -fno-tree-loop-distribute-patterns -fno-ident"
    gcc -x assembler-with-cpp -o start.o -c start.s
    gcc $CF -o helper.o -c helper.c
    cd stub
    gcc $CF -I.. -o driver.o -c driver.c
    gcc $CF -I.. -o drvhdr.o -c drvhdr.c
    ld -X -S -r -o stub.o ../start.o ../helper.o driver.o -T ../drv.ld
    gcc -O2 -I.. -o drvgen.exe ../drvgen.c drvhdr.o

`-fno-ident` keeps the `.comment` section out (the driver must be one
section), and `-fno-tree-loop-distribute-patterns` keeps GCC from calling
`memset`/`memcpy`, which the driver cannot link. Then, in BaseBox with
`cwsdpmi.exe` in the same directory:

    drvgen vbeaf.drv OemExt PlugAndPlayInit StartDriver stub.o

The result is a 19688-byte `VBEAF.DRV`; Allegro's `afinfo` lists it as
"FreeBE/AF stub driver implementation v1.2" with 17 modes, and `alaftest`
passes against it as well.
