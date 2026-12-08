# AF server transport tests (#19)

Guest-side test programs for the GEOS VBE/AF architecture in #19. They are
not part of the emulator build or CI; build and run them by hand.

## Test 1: real-mode callback round trip

| File | What it is |
|---|---|
| `afsrv.h` | Command block layout, test protocol 0.1 (shared by both programs) |
| `afsrv.c` | `AFSRV.EXE`: 32-bit DJGPP DPMI client, the server stub |
| `rmtest.c` | `RMTEST.EXE`: 16-bit real-mode client (OpenWatcom) |

`AFSRV` allocates a 4 KB command block in DOS memory (DPMI `0100h`), a
real-mode callback (DPMI `0303h`, through DJGPP's RETF wrapper) and a small
INT 2Fh stub, then starts the program on its command line as its child:

```
afsrv rmtest
```

`RMTEST` finds the server with the install check (`AX=DA00h` → `AL=FFh`,
`BX='AF'`, `ES:DI` = command block), then:

- checks the block header and the published callback address;
- sends PING commands through the block and a far call to the callback;
- checks that every general and segment register (except the caller's `DS`)
  and the stack pointer survive the call;
- checks the error paths: unknown operation, wrong size, and a call while
  `busy` is set (refused, no side effects: the server is never re-entered);
- runs 1000 round trips with distinct tokens and sequence numbers;
- checks that the block's guard area and its own data are untouched;
- measures the round-trip latency over at least 2 seconds (timer interrupts
  arrive during callbacks the whole time).

Run `rmtest` on its own first: it reports the largest free DOS block, the
baseline for the server's conventional-memory overhead.

### Build

```sh
cd tests/afsrv
~/vbeaf-tools/djgpp/bin/i586-pc-msdosdjgpp-gcc -O2 -Wall -Wextra -o afsrv.exe afsrv.c
WATCOM=~/watcom INCLUDE=~/watcom/h ~/watcom/binl64/wcl -q -za99 -bt=dos -ms -3 -ox -wx \
    -fe=rmtest.exe rmtest.c
```

`AFSRV` needs a DPMI host: `CWSDPMI.EXE` next to it (loaded automatically) or
`HDPMI32.EXE` started first (from the HX runtime; without `-r` it unloads
after its next client exits).

### Results in BaseBox (2026-12-08)

All 15 checks pass in every configuration:

| DPMI host | `[dos] ems` | Largest DOS block for the child | Latency (emulated) |
|---|---|---|---|
| none (baseline) | false / true | 597 KB | — |
| CWSDPMI r7 | false | 577 KB (−20 KB) | 3.7 µs |
| CWSDPMI r7 | true (VCPI) | 543 KB (−54 KB) | 3.7 µs |
| HDPMI32 2.24 | false | 575 KB (−22 KB) | 2.9 µs |
| HDPMI32 2.24 | true | 575 KB (−22 KB) | 2.9 µs |

The DOS overhead includes the DPMI host's resident part, the DJGPP stub and
transfer buffer, and the 4 KB command block. The emulated latency says
nothing about real hardware: BaseBox switches modes far faster than a 486 or
Pentium does. Real-hardware numbers, with and without EMM386, are still open.

## Test 2: 16-bit PM client calls 32-bit VBE/AF code in-process

| File | What it is |
|---|---|
| `pm16test.c` | `PM16TEST.EXE`: 16-bit DPMI client (OpenWatcom), the stand-in for GEOS32 |
| `thunk32.S` | 32-bit side of the 16→32 adapter |
| `thunk32.h` | `thunk32.S` assembled, as a C array (regenerate with the commands in `thunk32.S`) |

`PM16TEST` starts in real mode and enters protected mode as a **16-bit**
client (INT 2Fh/1687h), as GEOS32 does under HDPMI16. It then:

- allocates one 64 KB memory block (DPMI `0501h`) and three descriptors: a
  32-bit data/stack segment with a 4 GB limit (so near pointers to video
  memory work), a 32-bit code segment with the same base, and a 16-bit
  window for its own accesses;
- loads `VBEAF.DRV` into the block and checks it (signature, version ≥ 2.0,
  entry points), with defined "not available" results for a missing file
  and a corrupted signature;
- calls the driver through the adapter: the 16-bit side saves SS:ESP,
  switches to the block's 32-bit stack and far-calls `thunk32.S`, which
  loads DS/ES, pushes the cdecl arguments, calls the driver and returns with
  a 16-bit far return;
- runs `PlugAndPlayInit`, maps the linear framebuffer and sets the driver's
  near pointers, `InitDriver`, the mode list, `SetVideoMode` 640×480×16,
  `DrawRect` (checked in video memory) and 2000 further calls;
- checks SS:SP, DS, the high word of ESP and IF/DF after every call, a
  guard area in the block, and that a second allocate/map/free cycle loses
  no DPMI memory.

Each check line is also appended to `PM16TEST.LOG`, which is closed after
every line, so a hang shows how far the test got.

```sh
cd tests/afsrv
WATCOM=~/watcom INCLUDE=~/watcom/h ~/watcom/binl64/wcl -q -za99 -bt=dos -ms -3 -s -ox -wx \
    -fe=pm16test.exe pm16test.c
```

```
hdpmi16
pm16test                 (BaseBox driver, Z:\VBEAF.DRV)
hdpmi16
pm16test C:\STUB.DRV     (FreeBE/AF stub)
```

### Results in BaseBox (2026-12-08)

All 13 checks pass with BaseBox's driver and with the FreeBE/AF 1.2 stub
under HDPMI16 2.24, at CPL 3. With HDPMI16 and then HDPMI32 installed
resident (`-r`, in that order), `PM16TEST` and `AFSRV RMTEST` both pass, and
both hosts uninstall cleanly. That shows the two hosts can coexist; a 16-bit
client calling a 32-bit server while both run is not tested here.

The first allocate/map/free cycle leaves 8 KB with the host (its own
page-table or descriptor overhead); a second cycle loses nothing.

### Findings for the GEOS32 adapter (#6)

1. **Keep the driver's data and stack below 64 KB in its segment.** Drivers
   that call DPMI themselves (FreeBE/AF: INT 31h/`0300h` with ES:EDI) pass
   pointers into their own data and stack, and a host serving a 16-bit
   client only uses DI. With the 32-bit stack above 64 KB, the stub's
   `PlugAndPlayInit` hung.
2. **Set the memory pointers between `PlugAndPlayInit` and `InitDriver`**,
   as Allegro does: drivers copy `LinearMem`/`BankedMem` during
   `InitDriver`. Set afterwards, the stub drew from address 0 of the block
   over the host's memory.
3. A driver bug of that kind can take down BaseBox itself: with the host's
   descriptor tables overwritten, the emulator aborts ("INT:Inner
   level:Stack segment not writable") where a real CPU would fault.
4. Watcom's C exit path reloads DGROUP as a real-mode segment (`__GETDS`)
   and faults in protected mode; `PM16TEST` therefore ends with INT 21h/`4Ch`
   directly. GEOS32 doesn't use the Watcom runtime, so this only concerns
   test programs.
