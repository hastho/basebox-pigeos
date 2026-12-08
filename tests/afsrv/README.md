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
