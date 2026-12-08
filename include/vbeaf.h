/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  Copyright (C) 2026  The BaseBox / PC/GEOS contributors
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License along
 *  with this program; if not, write to the Free Software Foundation, Inc.,
 *  51 Franklin Street, Fifth Floor, Boston, MA 02110-1301, USA.
 */

#ifndef DOSBOX_VBEAF_H
#define DOSBOX_VBEAF_H

// BaseBox-native VBE/AF 2.0 driver (issue #2, milestone M1 #9).
//
// BaseBox generates a VBE/AF 2.0 driver file at start-up and serves it as
// Z:\VBEAF.DRV. Every driver function is a small 32-bit stub that loads the
// function index into EAX and executes a DOSBox callback; the emulator then
// reads the cdecl arguments from the guest stack and draws directly into
// emulated video memory. The application (Allegro, MGL, later GEOS32) loads
// and calls the file exactly like a FreeBE/AF or SciTech driver.
//
// The parts below are free of emulator state so they can be unit-tested.

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

class Section;

void VBEAF_Init(Section* sec);

namespace VbeAf {

// ---------------------------------------------------------------------------
// VBE/AF 2.0 driver structure layout (FreeBE/AF / Allegro 4.2 vbeaf.c).
// All pointers are 32-bit near pointers in the client's flat address space.
// ---------------------------------------------------------------------------

constexpr uint32_t Version = 0x200;
constexpr const char* Signature = "VBEAF.DRV";

// Per-mode and global attribute bits (afHave* in the VBE/AF specification).
enum Attribute : uint32_t {
	HaveMultiBuffer   = 0x0001,
	HaveVirtualScroll = 0x0002,
	HaveBankedBuffer  = 0x0004,
	HaveLinearBuffer  = 0x0008,
	HaveAccel2D       = 0x0010,
	HaveDualBuffers   = 0x0020,
	HaveHWCursor      = 0x0040,
	Have8BitDAC       = 0x0080,
	HaveTripleBuffer  = 0x0800,
};

// SetVideoMode mode-number flags.
constexpr uint16_t ModeFlagVirtualScroll = 0x1000;
constexpr uint16_t ModeFlagLinear        = 0x4000;
constexpr uint16_t ModeFlagDontClear     = 0x8000;
constexpr uint16_t ModeNumberMask        = 0x0fff;

// Device functions, in the order of their pointers in AF_DRIVER.
enum class Fn : uint8_t {
	GetVideoModeInfo,
	SetVideoMode,
	RestoreTextMode,
	GetClosestPixelClock,
	SaveRestoreState,
	SetDisplayStart,
	SetActiveBuffer,
	SetVisibleBuffer,
	GetDisplayStartStatus,
	EnableStereoMode,
	SetPaletteData,
	SetGammaCorrectData,
	SetBank,
	SetCursor,
	SetCursorPos,
	SetCursorColor,
	ShowCursor,
	WaitTillIdle,
	EnableDirectAccess,
	DisableDirectAccess,
	SetMix,
	Set8x8MonoPattern,
	Set8x8ColorPattern,
	Use8x8ColorPattern,
	SetLineStipple,
	SetLineStippleCount,
	SetClipRect,
	DrawScan,
	DrawPattScan,
	DrawColorPattScan,
	DrawScanList,
	DrawPattScanList,
	DrawColorPattScanList,
	DrawRect,
	DrawPattRect,
	DrawColorPattRect,
	DrawLine,
	DrawStippleLine,
	DrawTrap,
	DrawTri,
	DrawQuad,
	PutMonoImage,
	PutMonoImageLin,
	PutMonoImageBM,
	BitBlt,
	BitBltSys,
	BitBltLin,
	BitBltBM,
	SrcTransBlt,
	SrcTransBltSys,
	SrcTransBltLin,
	SrcTransBltBM,
	DstTransBlt,
	DstTransBltSys,
	DstTransBltLin,
	DstTransBltBM,
	StretchBlt,
	StretchBltSys,
	StretchBltLin,
	StretchBltBM,
	SrcTransStretchBlt,
	SrcTransStretchBltSys,
	SrcTransStretchBltLin,
	SrcTransStretchBltBM,
	DstTransStretchBlt,
	DstTransStretchBltSys,
	DstTransStretchBltLin,
	DstTransStretchBltBM,
	SetVideoInput,
	SetVideoOutput,
	StartVideoFrame,
	EndVideoFrame,
	Count
};
constexpr size_t NumDeviceFunctions = static_cast<size_t>(Fn::Count);

// Entry points that are not device functions get indices after them.
constexpr uint32_t EntryPlugAndPlayInit = NumDeviceFunctions;
constexpr uint32_t EntryInitDriver      = NumDeviceFunctions + 1;

const char* function_name(uint32_t index);

#pragma pack(push, 1)
struct DriverHeader {
	char Signature[12];
	uint32_t Version;
	uint32_t DriverRev;
	char OemVendorName[80];
	char OemCopyright[80];
	uint32_t AvailableModes; // near pointer, relocated by InitDriver
	uint32_t TotalMemory;    // KB
	uint32_t Attributes;
	uint32_t BankSize;       // KB
	uint32_t BankedBasePtr;  // physical
	uint32_t LinearSize;     // KB
	uint32_t LinearBasePtr;  // physical
	uint32_t LinearGranularity;
	uint32_t IOPortsTable;
	uint32_t IOMemoryBase[4];
	uint32_t IOMemoryLen[4];
	uint32_t LinearStridePad;
	uint16_t PCIVendorID;
	uint16_t PCIDeviceID;
	uint16_t PCISubSysVendorID;
	uint16_t PCISubSysID;
	uint32_t Checksum;
	uint32_t res2[6];
	uint32_t IOMemMaps[4];
	uint32_t BankedMem;
	uint32_t LinearMem;
	uint32_t res3[5];
	uint32_t BufferEndX;
	uint32_t BufferEndY;
	uint32_t OriginOffset;
	uint32_t OffscreenOffset;
	uint32_t OffscreenStartY;
	uint32_t OffscreenEndY;
	uint32_t res4[10];
	uint32_t SetBank32Len;
	uint32_t SetBank32;
	uint32_t Int86;
	uint32_t CallRealMode;
	uint32_t InitDriver;      // offset from start of driver
	uint32_t af10Funcs[40];
	uint32_t PlugAndPlayInit; // offset from start of driver
	uint32_t OemExt;
	uint32_t SupplementalExt;
	uint32_t DeviceFunctions[NumDeviceFunctions];
};

struct ModeInfo {
	uint16_t Attributes;
	uint16_t XResolution;
	uint16_t YResolution;
	uint16_t BytesPerScanLine;
	uint16_t BitsPerPixel;
	uint16_t MaxBuffers;
	uint8_t RedMaskSize;
	uint8_t RedFieldPosition;
	uint8_t GreenMaskSize;
	uint8_t GreenFieldPosition;
	uint8_t BlueMaskSize;
	uint8_t BlueFieldPosition;
	uint8_t RsvdMaskSize;
	uint8_t RsvdFieldPosition;
	uint16_t MaxBytesPerScanLine;
	uint16_t MaxScanLineWidth;
	uint16_t LinBytesPerScanLine;
	uint8_t BnkMaxBuffers;
	uint8_t LinMaxBuffers;
	uint8_t LinRedMaskSize;
	uint8_t LinRedFieldPosition;
	uint8_t LinGreenMaskSize;
	uint8_t LinGreenFieldPosition;
	uint8_t LinBlueMaskSize;
	uint8_t LinBlueFieldPosition;
	uint8_t LinRsvdMaskSize;
	uint8_t LinRsvdFieldPosition;
	uint32_t MaxPixelClock;
	uint32_t VideoCapabilities;
	uint16_t VideoMinXScale;
	uint16_t VideoMinYScale;
	uint16_t VideoMaxXScale;
	uint16_t VideoMaxYScale;
	uint8_t reserved[76];
};
#pragma pack(pop)

static_assert(offsetof(DriverHeader, AvailableModes) == 180);
static_assert(offsetof(DriverHeader, IOMemMaps) == 288);
static_assert(offsetof(DriverHeader, BufferEndX) == 332);
static_assert(offsetof(DriverHeader, InitDriver) == 412);
static_assert(offsetof(DriverHeader, PlugAndPlayInit) == 576);
static_assert(offsetof(DriverHeader, DeviceFunctions) == 588);
static_assert(sizeof(DriverHeader) == 588 + 4 * NumDeviceFunctions);
static_assert(sizeof(ModeInfo) == 128);

constexpr uint32_t device_function_offset(const Fn fn)
{
	return static_cast<uint32_t>(offsetof(DriverHeader, DeviceFunctions)) +
	       4 * static_cast<uint32_t>(fn);
}

// ---------------------------------------------------------------------------
// Modes and driver image
// ---------------------------------------------------------------------------

struct ModeDesc {
	uint16_t id = 0;         // AF mode number (= VESA mode number)
	uint16_t width = 0;
	uint16_t height = 0;
	uint8_t bits_per_pixel = 0;
	uint32_t pitch = 0;      // bytes per scan line
	uint32_t attributes = 0; // Attribute bits
	uint16_t max_buffers = 1; // full-screen buffers that fit in video memory
};

ModeInfo make_mode_info(const ModeDesc& mode);

struct ImageParams {
	std::vector<ModeDesc> modes = {};
	uint32_t total_memory_kb = 0;
	uint32_t linear_size_kb  = 0; // LinearSize; 0 = total_memory_kb
	uint32_t linear_base = 0;
	uint16_t callback_number = 0;
};

// Layout of a generated image, for tests and diagnostics.
struct ImageLayout {
	uint32_t mode_list_offset = 0;
	uint32_t stubs_offset = 0;
	uint32_t stub_size = 0;
};

constexpr uint32_t StubSize = 10; // mov eax,imm32 / callback / ret

// Offset of the stub for a function index (device function or entry
// point) inside an image built with the given layout.
uint32_t stub_offset(const ImageLayout& layout, uint32_t index);

std::vector<uint8_t> build_driver_image(const ImageParams& params,
                                        ImageLayout* layout_out = nullptr);

// ---------------------------------------------------------------------------
// Software drawing engine
// ---------------------------------------------------------------------------

enum class Mix : uint8_t { Replace = 0, And = 1, Or = 2, Xor = 3, Nop = 4 };

bool is_valid_mix(uint32_t mix);

struct Surface {
	uint8_t* mem = nullptr;   // start of video memory
	size_t mem_size = 0;      // bytes available at mem
	uint32_t pitch = 0;       // bytes per scan line
	uint16_t width = 0;       // drawable width in pixels
	uint16_t height = 0;      // drawable height in lines
	uint8_t bytes_per_pixel = 0;
};

struct ClipRect { // inclusive
	int32_t min_x = 0;
	int32_t min_y = 0;
	int32_t max_x = 0;
	int32_t max_y = 0;
};

enum class DrawResult : uint8_t { Drawn, Clipped, Empty, Rejected };

const char* to_string(DrawResult result);

// Fills width x height pixels at (left, top), clipped to both the clip
// rectangle and the surface. Never writes outside [mem, mem + mem_size).
DrawResult fill_rect(const Surface& surface, const ClipRect& clip,
                     int32_t left, int32_t top, int32_t width,
                     int32_t height, uint32_t color, Mix mix);

// Horizontal span on line y from min(x1, x2) up to, not including,
// max(x1, x2); clipped like fill_rect.
DrawResult draw_scan(const Surface& surface, const ClipRect& clip, int32_t y,
                     int32_t x1, int32_t x2, uint32_t color, Mix mix);

// Line between two 16.16 fixed-point points, both endpoints included, drawn
// with the same DDA as the FreeBE/AF stub driver (the pixel reference): one
// pixel per step along the major axis, the minor coordinate advanced by a
// truncated 16.16 step and rounded to the nearest pixel. Every pixel is
// clipped.
DrawResult draw_line(const Surface& surface, const ClipRect& clip,
                     int32_t x1, int32_t y1, int32_t x2, int32_t y2,
                     uint32_t color, Mix mix);

// A blit after clipping: copy width x height pixels from (src_x, src_y)
// to (dst_x, dst_y).
struct BlitRect {
	int32_t src_x = 0;
	int32_t src_y = 0;
	int32_t dst_x = 0;
	int32_t dst_y = 0;
	int32_t width = 0;
	int32_t height = 0;
};

// Clips the destination of a blit to the clip rectangle and the surface and
// moves the source by the same amount. Returns Empty when nothing is left,
// otherwise Drawn or Clipped with the remaining rectangle in out.
DrawResult clip_blit(const Surface& surface, const ClipRect& clip,
                     int32_t src_x, int32_t src_y, int32_t width,
                     int32_t height, int32_t dst_x, int32_t dst_y,
                     BlitRect& out);

// Writes an image (rows of r.width pixels, image_pitch bytes apart) to the
// already clipped destination of r, combining it with the mix. Source
// pixels equal to the transparent colour (at the surface's depth) are
// skipped. Rejected if the destination is not entirely inside the surface.
DrawResult put_image(const Surface& surface, const uint8_t* image,
                     size_t image_pitch, const BlitRect& r, Mix mix,
                     std::optional<uint32_t> transparent = std::nullopt);

// Writes a 1 bpp image to the already clipped destination of r. Pixel i of
// row n is bit (bit_offset + i) of the row starting at bits + n * pitch,
// most significant bit first. Set bits use the fore colour and mix, clear
// bits the back colour and mix (Mix::Nop leaves them unchanged). Rejected
// if the destination is not entirely inside the surface.
DrawResult put_mono_image(const Surface& surface, const uint8_t* bits,
                          size_t pitch, uint32_t bit_offset, const BlitRect& r,
                          uint32_t fore, Mix fore_mix, uint32_t back,
                          Mix back_mix);

// Copy within the surface (BitBlt). Overlapping source and destination are
// handled. Rejected if the clipped source is not entirely inside the
// surface.
DrawResult blit_rect(const Surface& surface, const ClipRect& clip,
                     int32_t src_x, int32_t src_y, int32_t width,
                     int32_t height, int32_t dst_x, int32_t dst_y, Mix mix,
                     std::optional<uint32_t> transparent = std::nullopt);

// --- Hardware cursor ------------------------------------------------------
//
// The AF cursor (AF_CURSOR) is 32x32: 32 rows of XOR mask, then 32 rows of
// AND mask, 4 bytes per row with the leftmost pixel in the highest bit of
// the first byte, then the hotspot (hotX, hotY). Pixel meaning:
//   AND=1 XOR=1 foreground   AND=1 XOR=0 background
//   AND=0 XOR=1 inverted     AND=0 XOR=0 transparent
// It is shown with the S3 cursor overlay: a 64x64 pattern of 2-bit pixels
// (A, B), 16 bytes per row, each group of 16 pixels stored as A (2 bytes)
// then B (2 bytes), highest bit first. A = NOT AND, B = XOR; pixels outside
// the 32x32 image are transparent (A=1, B=0).

constexpr int CursorSize             = 32;
constexpr size_t AfCursorBytes       = 32 * 4 * 2 + 2 * 4;
constexpr size_t CursorPatternBytes  = 64 * 64 * 2 / 8;
using CursorPattern = std::array<uint8_t, CursorPatternBytes>;

// Converts an AF_CURSOR (AfCursorBytes bytes) to the S3 overlay pattern.
CursorPattern build_cursor_pattern(const uint8_t* af_cursor);

// Where the overlay shows a cursor whose hotspot is at (x, y) on a
// width x height screen: origin of the visible part, and how many pattern
// pixels are cut off at the left and top. Not visible if no pixel of the
// 32x32 image is on screen.
struct CursorPlacement {
	bool visible       = false;
	uint16_t origin_x  = 0;
	uint16_t origin_y  = 0;
	uint8_t pattern_x  = 0;
	uint8_t pattern_y  = 0;
};
CursorPlacement place_cursor(int32_t x, int32_t y, uint32_t hot_x,
                             uint32_t hot_y, uint16_t width, uint16_t height);

// The cursor colour in the mode's pixel format: at 8 bpp red is a palette
// index; at 15, 16 and 32 bpp the RGB triple is packed (1555, 565, 8888).
uint32_t cursor_color(uint8_t bits_per_pixel, uint8_t red, uint8_t green,
                      uint8_t blue);

} // namespace VbeAf

#endif
