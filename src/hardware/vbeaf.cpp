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

#include "vbeaf.h"

#include <algorithm>
#include <array>
#include <cassert>
#include <cstdarg>
#include <cstdio>
#include <cstring>

#include "autoexec.h"
#include "callback.h"
#include "cpu.h"
#include "dos_system.h"
#include "inout.h"
#include "logging.h"
#include "mem.h"
#include "pci_bus.h"
#include "pic.h"
#include "regs.h"
#include "setup.h"
#include "vga.h"

#include "../ints/int10.h"

namespace VbeAf {

// ---------------------------------------------------------------------------
// Names
// ---------------------------------------------------------------------------

const char* function_name(const uint32_t index)
{
	static constexpr std::array<const char*, NumDeviceFunctions> names = {
	        "GetVideoModeInfo",      "SetVideoMode",
	        "RestoreTextMode",       "GetClosestPixelClock",
	        "SaveRestoreState",      "SetDisplayStart",
	        "SetActiveBuffer",       "SetVisibleBuffer",
	        "GetDisplayStartStatus", "EnableStereoMode",
	        "SetPaletteData",        "SetGammaCorrectData",
	        "SetBank",               "SetCursor",
	        "SetCursorPos",          "SetCursorColor",
	        "ShowCursor",            "WaitTillIdle",
	        "EnableDirectAccess",    "DisableDirectAccess",
	        "SetMix",                "Set8x8MonoPattern",
	        "Set8x8ColorPattern",    "Use8x8ColorPattern",
	        "SetLineStipple",        "SetLineStippleCount",
	        "SetClipRect",           "DrawScan",
	        "DrawPattScan",          "DrawColorPattScan",
	        "DrawScanList",          "DrawPattScanList",
	        "DrawColorPattScanList", "DrawRect",
	        "DrawPattRect",          "DrawColorPattRect",
	        "DrawLine",              "DrawStippleLine",
	        "DrawTrap",              "DrawTri",
	        "DrawQuad",              "PutMonoImage",
	        "PutMonoImageLin",       "PutMonoImageBM",
	        "BitBlt",                "BitBltSys",
	        "BitBltLin",             "BitBltBM",
	        "SrcTransBlt",           "SrcTransBltSys",
	        "SrcTransBltLin",        "SrcTransBltBM",
	        "DstTransBlt",           "DstTransBltSys",
	        "DstTransBltLin",        "DstTransBltBM",
	        "StretchBlt",            "StretchBltSys",
	        "StretchBltLin",         "StretchBltBM",
	        "SrcTransStretchBlt",    "SrcTransStretchBltSys",
	        "SrcTransStretchBltLin", "SrcTransStretchBltBM",
	        "DstTransStretchBlt",    "DstTransStretchBltSys",
	        "DstTransStretchBltLin", "DstTransStretchBltBM",
	        "SetVideoInput",         "SetVideoOutput",
	        "StartVideoFrame",       "EndVideoFrame"};
	if (index < names.size()) {
		return names[index];
	}
	if (index == EntryPlugAndPlayInit) {
		return "PlugAndPlayInit";
	}
	if (index == EntryInitDriver) {
		return "InitDriver";
	}
	return "unknown";
}

const char* to_string(const DrawResult result)
{
	switch (result) {
	case DrawResult::Drawn: return "drawn";
	case DrawResult::Clipped: return "clipped";
	case DrawResult::Empty: return "empty";
	case DrawResult::Rejected: return "rejected";
	}
	return "unknown";
}

// ---------------------------------------------------------------------------
// Modes and driver image
// ---------------------------------------------------------------------------

ModeInfo make_mode_info(const ModeDesc& mode)
{
	ModeInfo info = {};
	info.Attributes          = static_cast<uint16_t>(mode.attributes);
	info.XResolution         = mode.width;
	info.YResolution         = mode.height;
	info.BytesPerScanLine    = static_cast<uint16_t>(mode.pitch);
	info.BitsPerPixel        = mode.bits_per_pixel;
	info.MaxBuffers          = mode.max_buffers;
	info.MaxBytesPerScanLine = static_cast<uint16_t>(mode.pitch);
	info.MaxScanLineWidth    = mode.width;
	info.LinBytesPerScanLine = static_cast<uint16_t>(mode.pitch);
	info.BnkMaxBuffers       = static_cast<uint8_t>(std::min<uint16_t>(mode.max_buffers, 0xff));
	info.LinMaxBuffers       = static_cast<uint8_t>(std::min<uint16_t>(mode.max_buffers, 0xff));

	struct Masks {
		uint8_t r_size, r_pos, g_size, g_pos, b_size, b_pos, x_size, x_pos;
	};
	Masks m = {};
	switch (mode.bits_per_pixel) {
	case 15: m = {5, 10, 5, 5, 5, 0, 1, 15}; break;
	case 16: m = {5, 11, 6, 5, 5, 0, 0, 0}; break;
	case 32: m = {8, 16, 8, 8, 8, 0, 8, 24}; break;
	default: break; // 8 bpp: palette, no masks
	}
	info.RedMaskSize           = m.r_size;
	info.RedFieldPosition      = m.r_pos;
	info.GreenMaskSize         = m.g_size;
	info.GreenFieldPosition    = m.g_pos;
	info.BlueMaskSize          = m.b_size;
	info.BlueFieldPosition     = m.b_pos;
	info.RsvdMaskSize          = m.x_size;
	info.RsvdFieldPosition     = m.x_pos;
	info.LinRedMaskSize        = m.r_size;
	info.LinRedFieldPosition   = m.r_pos;
	info.LinGreenMaskSize      = m.g_size;
	info.LinGreenFieldPosition = m.g_pos;
	info.LinBlueMaskSize       = m.b_size;
	info.LinBlueFieldPosition  = m.b_pos;
	info.LinRsvdMaskSize       = m.x_size;
	info.LinRsvdFieldPosition  = m.x_pos;
	return info;
}

uint32_t stub_offset(const ImageLayout& layout, const uint32_t index)
{
	return layout.stubs_offset + index * layout.stub_size;
}

static void put_le16(std::vector<uint8_t>& image, const size_t offset,
                     const uint16_t value)
{
	image.at(offset)     = static_cast<uint8_t>(value & 0xff);
	image.at(offset + 1) = static_cast<uint8_t>(value >> 8);
}

static void put_le32(std::vector<uint8_t>& image, const size_t offset,
                     const uint32_t value)
{
	put_le16(image, offset, static_cast<uint16_t>(value & 0xffff));
	put_le16(image, offset + 2, static_cast<uint16_t>(value >> 16));
}

static void put_string(std::vector<uint8_t>& image, const size_t offset,
                       const size_t field_size, const char* text)
{
	const auto len = std::min(strlen(text), field_size - 1);
	std::copy_n(text, len, image.begin() + static_cast<ptrdiff_t>(offset));
}

std::vector<uint8_t> build_driver_image(const ImageParams& params,
                                        ImageLayout* layout_out)
{
	ImageLayout layout = {};
	layout.mode_list_offset = sizeof(DriverHeader);
	layout.stubs_offset = layout.mode_list_offset +
	                      2 * static_cast<uint32_t>(params.modes.size() + 1);
	layout.stub_size = StubSize;

	constexpr uint32_t num_stubs = NumDeviceFunctions + 2;
	std::vector<uint8_t> image(stub_offset(layout, num_stubs), 0);

	// Header
	put_string(image, offsetof(DriverHeader, Signature), 12, Signature);
	put_le32(image, offsetof(DriverHeader, Version), Version);
	put_le32(image, offsetof(DriverHeader, DriverRev), 1);
	put_string(image, offsetof(DriverHeader, OemVendorName), 80, "BaseBox");
	put_string(image,
	           offsetof(DriverHeader, OemCopyright),
	           80,
	           "BaseBox VBE/AF 2.0 driver, GPL-2.0-or-later");
	put_le32(image, offsetof(DriverHeader, AvailableModes), layout.mode_list_offset);
	put_le32(image, offsetof(DriverHeader, TotalMemory), params.total_memory_kb);

	uint32_t global_attributes = 0;
	for (const auto& mode : params.modes) {
		global_attributes |= mode.attributes;
	}
	put_le32(image, offsetof(DriverHeader, Attributes), global_attributes);
	put_le32(image, offsetof(DriverHeader, BankSize), 64);
	put_le32(image, offsetof(DriverHeader, BankedBasePtr), 0xa0000);
	put_le32(image, offsetof(DriverHeader, LinearSize),
	         params.linear_size_kb ? params.linear_size_kb
	                               : params.total_memory_kb);
	put_le32(image, offsetof(DriverHeader, LinearBasePtr), params.linear_base);
	put_le32(image, offsetof(DriverHeader, LinearGranularity), 4);

	// Entry points are offsets from the start of the driver; device
	// functions stay null until InitDriver relocates them.
	put_le32(image,
	         offsetof(DriverHeader, PlugAndPlayInit),
	         stub_offset(layout, EntryPlugAndPlayInit));
	put_le32(image,
	         offsetof(DriverHeader, InitDriver),
	         stub_offset(layout, EntryInitDriver));

	// Mode list
	auto pos = layout.mode_list_offset;
	for (const auto& mode : params.modes) {
		put_le16(image, pos, mode.id);
		pos += 2;
	}
	put_le16(image, pos, 0xffff);

	// Stubs: mov eax, index / callback cb / ret
	for (uint32_t index = 0; index < num_stubs; ++index) {
		const auto at = stub_offset(layout, index);
		image.at(at) = 0xb8;
		put_le32(image, at + 1, index);
		image.at(at + 5) = 0xfe;
		image.at(at + 6) = 0x38;
		put_le16(image, at + 7, params.callback_number);
		image.at(at + 9) = 0xc3;
	}

	if (layout_out) {
		*layout_out = layout;
	}
	return image;
}

// ---------------------------------------------------------------------------
// Software drawing engine
// ---------------------------------------------------------------------------

bool is_valid_mix(const uint32_t mix)
{
	return mix <= static_cast<uint32_t>(Mix::Nop);
}

static inline uint32_t apply_mix(const uint32_t dst, const uint32_t src,
                                 const Mix mix)
{
	switch (mix) {
	case Mix::Replace: return src;
	case Mix::And: return dst & src;
	case Mix::Or: return dst | src;
	case Mix::Xor: return dst ^ src;
	case Mix::Nop: return dst;
	}
	return dst;
}

DrawResult fill_rect(const Surface& s, const ClipRect& clip, const int32_t left,
                     const int32_t top, const int32_t width,
                     const int32_t height, const uint32_t color, const Mix mix)
{
	const auto bpp = s.bytes_per_pixel;
	if (!s.mem || (bpp != 1 && bpp != 2 && bpp != 4) || s.pitch == 0) {
		return DrawResult::Rejected;
	}
	if (width <= 0 || height <= 0) {
		return DrawResult::Empty;
	}

	// Requested area, inclusive, in 64-bit to avoid overflow.
	const int64_t x1 = left;
	const int64_t y1 = top;
	const int64_t x2 = x1 + width - 1;
	const int64_t y2 = y1 + height - 1;

	// Effective bounds: clip rectangle intersected with the surface.
	const int64_t bx1 = std::max<int64_t>(clip.min_x, 0);
	const int64_t by1 = std::max<int64_t>(clip.min_y, 0);
	const int64_t bx2 = std::min<int64_t>(clip.max_x, s.width - 1);
	const int64_t by2 = std::min<int64_t>(clip.max_y, s.height - 1);

	const int64_t cx1 = std::max(x1, bx1);
	const int64_t cy1 = std::max(y1, by1);
	const int64_t cx2 = std::min(x2, bx2);
	const int64_t cy2 = std::min(y2, by2);
	if (cx1 > cx2 || cy1 > cy2) {
		return DrawResult::Empty;
	}

	// Never touch memory outside the surface.
	const auto last_byte = static_cast<uint64_t>(cy2) * s.pitch +
	                       static_cast<uint64_t>(cx2 + 1) * bpp;
	if (last_byte > s.mem_size) {
		return DrawResult::Rejected;
	}

	const auto clipped = (cx1 != x1 || cy1 != y1 || cx2 != x2 || cy2 != y2);
	const auto count   = static_cast<size_t>(cx2 - cx1 + 1);

	for (auto y = cy1; y <= cy2; ++y) {
		uint8_t* p = s.mem + static_cast<size_t>(y) * s.pitch +
		             static_cast<size_t>(cx1) * bpp;
		switch (bpp) {
		case 1:
			if (mix == Mix::Replace) {
				memset(p, static_cast<int>(color & 0xff), count);
			} else {
				for (size_t i = 0; i < count; ++i) {
					p[i] = static_cast<uint8_t>(
					        apply_mix(p[i], color & 0xff, mix));
				}
			}
			break;
		case 2:
			for (size_t i = 0; i < count; ++i, p += 2) {
				const uint32_t dst = p[0] | (p[1] << 8);
				const auto v = apply_mix(dst, color & 0xffff, mix);
				p[0] = static_cast<uint8_t>(v & 0xff);
				p[1] = static_cast<uint8_t>(v >> 8);
			}
			break;
		case 4:
			for (size_t i = 0; i < count; ++i, p += 4) {
				const uint32_t dst = p[0] | (p[1] << 8) |
				                     (p[2] << 16) |
				                     (static_cast<uint32_t>(p[3]) << 24);
				const auto v = apply_mix(dst, color, mix);
				p[0] = static_cast<uint8_t>(v & 0xff);
				p[1] = static_cast<uint8_t>((v >> 8) & 0xff);
				p[2] = static_cast<uint8_t>((v >> 16) & 0xff);
				p[3] = static_cast<uint8_t>(v >> 24);
			}
			break;
		}
	}
	return clipped ? DrawResult::Clipped : DrawResult::Drawn;
}


// --- Pixel helpers --------------------------------------------------------

static bool is_valid_surface(const Surface& s)
{
	const auto bpp = s.bytes_per_pixel;
	return s.mem && (bpp == 1 || bpp == 2 || bpp == 4) && s.pitch != 0;
}

static inline uint32_t load_pixel(const uint8_t* p, const uint8_t bpp)
{
	switch (bpp) {
	case 1: return p[0];
	case 2: return static_cast<uint32_t>(p[0] | (p[1] << 8));
	default:
		return p[0] | (p[1] << 8) | (p[2] << 16) |
		       (static_cast<uint32_t>(p[3]) << 24);
	}
}

static inline void store_pixel(uint8_t* p, const uint8_t bpp, const uint32_t v)
{
	p[0] = static_cast<uint8_t>(v & 0xff);
	if (bpp >= 2) {
		p[1] = static_cast<uint8_t>((v >> 8) & 0xff);
	}
	if (bpp == 4) {
		p[2] = static_cast<uint8_t>((v >> 16) & 0xff);
		p[3] = static_cast<uint8_t>(v >> 24);
	}
}

static inline uint32_t pixel_mask(const uint8_t bpp)
{
	return bpp == 1 ? 0xffu : (bpp == 2 ? 0xffffu : 0xffffffffu);
}

// Inclusive drawing bounds: the clip rectangle intersected with the surface.
struct Bounds {
	int64_t x1, y1, x2, y2;
};

static Bounds bounds_of(const Surface& s, const ClipRect& clip)
{
	return {std::max<int64_t>(clip.min_x, 0),
	        std::max<int64_t>(clip.min_y, 0),
	        std::min<int64_t>(clip.max_x, static_cast<int64_t>(s.width) - 1),
	        std::min<int64_t>(clip.max_y, static_cast<int64_t>(s.height) - 1)};
}

// Byte offset just past pixel (x, y); used to check against mem_size.
static inline uint64_t end_offset(const Surface& s, const int64_t x, const int64_t y)
{
	return static_cast<uint64_t>(y) * s.pitch +
	       static_cast<uint64_t>(x + 1) * s.bytes_per_pixel;
}

// --- Scans and lines ------------------------------------------------------

DrawResult draw_scan(const Surface& s, const ClipRect& clip, const int32_t y,
                     const int32_t x1, const int32_t x2, const uint32_t color,
                     const Mix mix)
{
	if (!is_valid_surface(s)) {
		return DrawResult::Rejected;
	}
	const int64_t lo = std::min(x1, x2);
	const int64_t hi = std::max(x1, x2); // exclusive
	if (hi == lo) {
		return DrawResult::Empty;
	}
	// Narrow the span to just beyond the surface so that its width fits
	// fill_rect's 32-bit arguments; everything cut here is clipped anyway.
	const int64_t nlo = std::max<int64_t>(lo, -1);
	const int64_t nhi = std::min<int64_t>(hi, static_cast<int64_t>(s.width) + 1);
	if (nhi <= nlo) {
		return DrawResult::Empty;
	}
	const auto result = fill_rect(s, clip, static_cast<int32_t>(nlo), y,
	                              static_cast<int32_t>(nhi - nlo), 1, color, mix);
	if (result == DrawResult::Drawn && (nlo != lo || nhi != hi)) {
		return DrawResult::Clipped;
	}
	return result;
}

DrawResult draw_line(const Surface& s, const ClipRect& clip, const int32_t fx1,
                     const int32_t fy1, const int32_t fx2, const int32_t fy2,
                     const uint32_t color, const Mix mix)
{
	if (!is_valid_surface(s)) {
		return DrawResult::Rejected;
	}
	// Division rounding towards minus infinity.
	auto floor_div = [](const int64_t a, const int64_t d) {
		return a >= 0 ? a / d : -((-a + d - 1) / d);
	};
	// 16.16 fixed point to the nearest pixel (floor of value + 0.5).
	auto to_pixel = [&](const int32_t v) {
		return floor_div(static_cast<int64_t>(v) + 0x8000, 0x10000);
	};
	// The same DDA as the FreeBE/AF stub driver, the pixel reference: step
	// one pixel along the major axis (x if |dx| > |dy|), and add a 16.16
	// step, truncated towards zero, to the minor coordinate, rounding it to
	// the nearest pixel at each step. Computed in 64 bits, so that extreme
	// coordinates cannot overflow.
	const int64_t x1 = fx1, y1 = fy1, x2 = fx2, y2 = fy2;
	const bool x_major = (x1 > x2 ? x1 - x2 : x2 - x1) > (y1 > y2 ? y1 - y2 : y2 - y1);
	const int64_t major_from = to_pixel(static_cast<int32_t>(x_major ? x1 : y1));
	const int64_t major_to   = to_pixel(static_cast<int32_t>(x_major ? x2 : y2));
	const int64_t minor_from = x_major ? y1 : x1;
	const int64_t minor_to   = x_major ? y2 : x2;
	const int64_t dir        = major_from < major_to ? 1 : -1;
	const int64_t steps      = (major_to - major_from) * dir;
	const int64_t delta      = steps ? (minor_to - minor_from) / steps : 0;

	const auto b    = bounds_of(s, clip);
	const auto bpp  = s.bytes_per_pixel;
	const auto src  = color & pixel_mask(bpp);

	bool drawn = false, clipped = false, rejected = false;
	int64_t minor = minor_from;
	for (int64_t i = 0, major = major_from; i <= steps; ++i, major += dir, minor += delta) {
		const int64_t m = floor_div(minor + 0x8000, 0x10000);
		const int64_t x = x_major ? major : m;
		const int64_t y = x_major ? m : major;
		if (x >= b.x1 && x <= b.x2 && y >= b.y1 && y <= b.y2) {
			if (end_offset(s, x, y) > s.mem_size) {
				rejected = true;
			} else {
				uint8_t* p = s.mem + static_cast<size_t>(y) * s.pitch +
				             static_cast<size_t>(x) * bpp;
				store_pixel(p, bpp, apply_mix(load_pixel(p, bpp), src, mix));
				drawn = true;
			}
		} else {
			clipped = true;
		}
	}
	if (rejected) {
		return DrawResult::Rejected;
	}
	if (!drawn) {
		return DrawResult::Empty;
	}
	return clipped ? DrawResult::Clipped : DrawResult::Drawn;
}

// --- Blits ----------------------------------------------------------------

DrawResult clip_blit(const Surface& s, const ClipRect& clip, const int32_t src_x,
                     const int32_t src_y, const int32_t width,
                     const int32_t height, const int32_t dst_x,
                     const int32_t dst_y, BlitRect& out)
{
	if (!is_valid_surface(s)) {
		return DrawResult::Rejected;
	}
	if (width <= 0 || height <= 0) {
		return DrawResult::Empty;
	}
	const auto b     = bounds_of(s, clip);
	const int64_t x1 = dst_x;
	const int64_t y1 = dst_y;
	const int64_t x2 = x1 + width - 1;
	const int64_t y2 = y1 + height - 1;

	const int64_t cx1 = std::max(x1, b.x1);
	const int64_t cy1 = std::max(y1, b.y1);
	const int64_t cx2 = std::min(x2, b.x2);
	const int64_t cy2 = std::min(y2, b.y2);
	if (cx1 > cx2 || cy1 > cy2) {
		return DrawResult::Empty;
	}
	const int64_t sx = static_cast<int64_t>(src_x) + (cx1 - x1);
	const int64_t sy = static_cast<int64_t>(src_y) + (cy1 - y1);
	if (sx < INT32_MIN || sx > INT32_MAX || sy < INT32_MIN || sy > INT32_MAX) {
		return DrawResult::Rejected;
	}
	out.src_x  = static_cast<int32_t>(sx);
	out.src_y  = static_cast<int32_t>(sy);
	out.dst_x  = static_cast<int32_t>(cx1);
	out.dst_y  = static_cast<int32_t>(cy1);
	out.width  = static_cast<int32_t>(cx2 - cx1 + 1);
	out.height = static_cast<int32_t>(cy2 - cy1 + 1);
	const bool clipped = (cx1 != x1 || cy1 != y1 || cx2 != x2 || cy2 != y2);
	return clipped ? DrawResult::Clipped : DrawResult::Drawn;
}

// True if the rectangle lies inside the surface and its memory.
static bool rect_inside(const Surface& s, const int64_t x, const int64_t y,
                        const int64_t w, const int64_t h)
{
	if (x < 0 || y < 0 || w <= 0 || h <= 0 || x + w > s.width ||
	    y + h > s.height) {
		return false;
	}
	return end_offset(s, x + w - 1, y + h - 1) <= s.mem_size;
}

DrawResult put_image(const Surface& s, const uint8_t* image,
                     const size_t image_pitch, const BlitRect& r, const Mix mix,
                     const std::optional<uint32_t> transparent)
{
	if (!is_valid_surface(s) || !image) {
		return DrawResult::Rejected;
	}
	if (r.width <= 0 || r.height <= 0) {
		return DrawResult::Empty;
	}
	const auto bpp       = s.bytes_per_pixel;
	const auto row_bytes = static_cast<size_t>(r.width) * bpp;
	if (image_pitch < row_bytes ||
	    !rect_inside(s, r.dst_x, r.dst_y, r.width, r.height)) {
		return DrawResult::Rejected;
	}
	for (int32_t row = 0; row < r.height; ++row) {
		const uint8_t* src = image + static_cast<size_t>(row) * image_pitch;
		uint8_t* dst = s.mem + static_cast<size_t>(r.dst_y + row) * s.pitch +
		               static_cast<size_t>(r.dst_x) * bpp;
		if (mix == Mix::Replace && !transparent) {
			memcpy(dst, src, row_bytes);
			continue;
		}
		const auto mask = pixel_mask(bpp);
		const auto key  = transparent.value_or(0) & mask;
		for (int32_t i = 0; i < r.width; ++i, src += bpp, dst += bpp) {
			const auto value = load_pixel(src, bpp);
			if (transparent && value == key) {
				continue;
			}
			store_pixel(dst, bpp, apply_mix(load_pixel(dst, bpp), value, mix));
		}
	}
	return DrawResult::Drawn;
}

DrawResult put_mono_image(const Surface& s, const uint8_t* bits,
                          const size_t pitch, const uint32_t bit_offset,
                          const BlitRect& r, const uint32_t fore,
                          const Mix fore_mix, const uint32_t back,
                          const Mix back_mix)
{
	if (!is_valid_surface(s) || !bits) {
		return DrawResult::Rejected;
	}
	if (r.width <= 0 || r.height <= 0) {
		return DrawResult::Empty;
	}
	const auto last_bit = static_cast<uint64_t>(bit_offset) +
	                      static_cast<uint64_t>(r.width) - 1;
	if (last_bit / 8 >= pitch ||
	    !rect_inside(s, r.dst_x, r.dst_y, r.width, r.height)) {
		return DrawResult::Rejected;
	}
	const auto bpp  = s.bytes_per_pixel;
	const auto mask = pixel_mask(bpp);
	for (int32_t row = 0; row < r.height; ++row) {
		const uint8_t* src = bits + static_cast<size_t>(row) * pitch;
		uint8_t* dst = s.mem + static_cast<size_t>(r.dst_y + row) * s.pitch +
		               static_cast<size_t>(r.dst_x) * bpp;
		for (int32_t i = 0; i < r.width; ++i, dst += bpp) {
			const uint32_t bit = bit_offset + static_cast<uint32_t>(i);
			const bool set     = (src[bit >> 3] & (0x80u >> (bit & 7))) != 0;
			const auto mix     = set ? fore_mix : back_mix;
			if (mix == Mix::Nop) {
				continue;
			}
			const auto color = (set ? fore : back) & mask;
			store_pixel(dst, bpp, apply_mix(load_pixel(dst, bpp), color, mix));
		}
	}
	return DrawResult::Drawn;
}

DrawResult blit_rect(const Surface& s, const ClipRect& clip, const int32_t src_x,
                     const int32_t src_y, const int32_t width,
                     const int32_t height, const int32_t dst_x,
                     const int32_t dst_y, const Mix mix,
                     const std::optional<uint32_t> transparent)
{
	BlitRect r        = {};
	const auto result = clip_blit(s, clip, src_x, src_y, width, height,
	                              dst_x, dst_y, r);
	if (result == DrawResult::Empty || result == DrawResult::Rejected) {
		return result;
	}
	if (!rect_inside(s, r.src_x, r.src_y, r.width, r.height)) {
		return DrawResult::Rejected;
	}
	// Copy the source first, so overlapping areas behave like a copy of
	// the original pixels in every direction.
	const auto bpp       = s.bytes_per_pixel;
	const auto row_bytes = static_cast<size_t>(r.width) * bpp;
	thread_local std::vector<uint8_t> tmp;
	tmp.resize(row_bytes * static_cast<size_t>(r.height));
	for (int32_t row = 0; row < r.height; ++row) {
		memcpy(tmp.data() + static_cast<size_t>(row) * row_bytes,
		       s.mem + static_cast<size_t>(r.src_y + row) * s.pitch +
		               static_cast<size_t>(r.src_x) * bpp,
		       row_bytes);
	}
	const auto written = put_image(s, tmp.data(), row_bytes, r, mix, transparent);
	return written == DrawResult::Drawn ? result : written;
}

// --- Hardware cursor ------------------------------------------------------

CursorPattern build_cursor_pattern(const uint8_t* af_cursor)
{
	CursorPattern pattern = {};
	// All transparent: A = 1, B = 0
	for (size_t row = 0; row < 64; ++row) {
		for (size_t group = 0; group < 4; ++group) {
			const size_t o  = row * 16 + group * 4;
			pattern[o]      = 0xff;
			pattern[o + 1]  = 0xff;
			pattern[o + 2]  = 0x00;
			pattern[o + 3]  = 0x00;
		}
	}
	if (!af_cursor) {
		return pattern;
	}
	const uint8_t* xor_mask = af_cursor;
	const uint8_t* and_mask = af_cursor + CursorSize * 4;
	for (size_t row = 0; row < static_cast<size_t>(CursorSize); ++row) {
		// The 32 pixels of a row are pattern groups 0 and 1.
		for (size_t byte = 0; byte < 4; ++byte) {
			const size_t o = row * 16 + (byte / 2) * 4 + (byte % 2);
			pattern[o]     = static_cast<uint8_t>(~and_mask[row * 4 + byte]);
			pattern[o + 2] = xor_mask[row * 4 + byte];
		}
	}
	return pattern;
}

CursorPlacement place_cursor(const int32_t x, const int32_t y,
                             const uint32_t hot_x, const uint32_t hot_y,
                             const uint16_t width, const uint16_t height)
{
	CursorPlacement p = {};
	const int64_t left = static_cast<int64_t>(x) - hot_x;
	const int64_t top  = static_cast<int64_t>(y) - hot_y;
	if (left >= width || top >= height || left + CursorSize <= 0 ||
	    top + CursorSize <= 0) {
		return p;
	}
	p.visible   = true;
	p.origin_x  = static_cast<uint16_t>(left < 0 ? 0 : left);
	p.origin_y  = static_cast<uint16_t>(top < 0 ? 0 : top);
	p.pattern_x = static_cast<uint8_t>(left < 0 ? -left : 0);
	p.pattern_y = static_cast<uint8_t>(top < 0 ? -top : 0);
	return p;
}

uint32_t cursor_color(const uint8_t bits_per_pixel, const uint8_t red,
                      const uint8_t green, const uint8_t blue)
{
	switch (bits_per_pixel) {
	case 8: return red;
	case 15:
		return static_cast<uint32_t>((red >> 3) << 10 | (green >> 3) << 5 |
		                             (blue >> 3));
	case 16:
		return static_cast<uint32_t>((red >> 3) << 11 | (green >> 2) << 5 |
		                             (blue >> 3));
	default:
		return static_cast<uint32_t>(red) << 16 |
		       static_cast<uint32_t>(green) << 8 | blue;
	}
}

} // namespace VbeAf

// ---------------------------------------------------------------------------
// Emulator integration
// ---------------------------------------------------------------------------

using namespace VbeAf;

namespace {

// Candidate modes: VESA numbers present in the S3 mode table.
constexpr std::array<uint16_t, 9> candidate_modes = {
        0x101, 0x103, 0x105, // 8 bpp
        0x111, 0x114, 0x117, // 16 bpp
        0x112, 0x115, 0x118, // 32 bpp
};

// Functions with a non-null pointer after InitDriver.
const std::vector<Fn> implemented_functions = {
        Fn::GetVideoModeInfo,
        Fn::SetVideoMode,
        Fn::RestoreTextMode,
        Fn::SetDisplayStart,
        Fn::SetActiveBuffer,
        Fn::SetVisibleBuffer,
        Fn::GetDisplayStartStatus,
        Fn::SetPaletteData,
        Fn::SetBank,
        Fn::WaitTillIdle,
        Fn::EnableDirectAccess,
        Fn::DisableDirectAccess,
        Fn::SetMix,
        Fn::SetClipRect,
        Fn::DrawScan,
        Fn::DrawRect,
        Fn::DrawLine,
        Fn::PutMonoImage,
        Fn::BitBlt,
        Fn::BitBltSys,
        Fn::SrcTransBlt,
        Fn::SrcTransBltSys,
};

// Relocated only with [vbeaf] hwcursor = true.
const std::vector<Fn> cursor_functions = {
        Fn::SetCursor,
        Fn::SetCursorPos,
        Fn::SetCursorColor,
        Fn::ShowCursor,
};

struct State {
	bool enabled  = false;
	bool trace    = false;
	bool strict   = true;
	bool hwcursor = false;

	callback_number_t callback = 0;
	ImageLayout layout         = {};
	std::vector<ModeDesc> modes = {};

	// Set by InitDriver
	bool initialized   = false;
	uint32_t dc_near   = 0; // driver structure, client near pointer
	PhysPt dc_linear   = 0; // driver structure, linear address

	// Current mode
	const ModeDesc* mode = nullptr;
	ClipRect clip        = {};
	Mix fore_mix         = Mix::Replace;
	Mix back_mix         = Mix::Replace; // clear bits of mono images

	// Buffers: num_buffers buffers of buffer_lines lines each, stacked
	// from the start of video memory; off-screen memory follows them.
	uint32_t total_lines    = 0; // whole lines in video memory
	uint32_t buffer_lines   = 0;
	uint32_t num_buffers    = 0;
	uint32_t active_buffer  = 0; // origin of all drawing coordinates
	uint32_t visible_buffer = 0;
	int32_t display_x       = 0; // display start within the visible buffer
	int32_t display_y       = 0;

	// waitVRT: the calling function is re-executed until the new display
	// start has been latched (see wait_for_latch).
	bool vsync_wait      = false;
	uint32_t vsync_fn    = 0;
	uint32_t vsync_esp   = 0;
	double vsync_target  = 0.0;

	// Hardware cursor: kept across mode sets, shown with the S3 overlay
	// from a pattern in the last KB of video memory.
	CursorPattern cursor_pattern = build_cursor_pattern(nullptr);
	uint32_t cursor_hot_x        = 0;
	uint32_t cursor_hot_y        = 0;
	int32_t cursor_x             = 0;
	int32_t cursor_y             = 0;
	uint8_t cursor_rgb[3]        = {255, 255, 255};
	bool cursor_color_set        = false; // SetCursorColor called
	bool cursor_visible          = false;
};

State state = {};

// Video memory available to programs: all of it, less the cursor
// pattern's KB at the end when the hardware cursor is enabled.
uint32_t usable_vmem(const bool hwcursor)
{
	return vga.vmemsize - (hwcursor ? static_cast<uint32_t>(CursorPatternBytes) : 0);
}
uint32_t usable_vmem()
{
	return usable_vmem(state.hwcursor);
}

void update_cursor();

// Arguments of the current call. cdecl: [esp] is the return address,
// then the arguments, the driver structure pointer first.
class CallArgs {
public:
	CallArgs()
	{
		const uint32_t sp = cpu.stack.big ? reg_esp : reg_sp;
		base = SegPhys(ss) + sp + 4;
	}
	uint32_t u32(const int n) const
	{
		return mem_readd(base + 4 * static_cast<PhysPt>(n));
	}
	int32_t s32(const int n) const
	{
		return static_cast<int32_t>(u32(n));
	}

private:
	PhysPt base = 0;
};

// Checks that [offset, offset + len) lies inside the client's DS segment
// and returns its linear address.
bool ds_range(const uint32_t offset, const uint32_t len, PhysPt& linear)
{
	if (len == 0 || offset + len < offset) {
		return false;
	}
	if (cpu.pmode && !GETFLAG(VM)) {
		Descriptor desc;
		if (!cpu.gdt.GetDescriptor(SegValue(ds), desc)) {
			return false;
		}
		const auto type = desc.Type();
		const bool expand_down = (type >= DESC_DATA_ED_RO_NA &&
		                          type <= DESC_DATA_ED_RW_A);
		if (!expand_down && offset + len - 1 > desc.GetLimit()) {
			return false;
		}
	} else if (offset + len > 0x10000) {
		return false;
	}
	linear = SegPhys(ds) + offset;
	return true;
}

void trace(const uint32_t index, const char* format, ...)
        GCC_ATTRIBUTE(__format__(__printf__, 2, 3));

void trace(const uint32_t index, const char* format, ...)
{
	if (!state.trace) {
		return;
	}
	char buf[256];
	va_list args;
	va_start(args, format);
	vsnprintf(buf, sizeof(buf), format, args);
	va_end(args);
	LOG_MSG("VBEAF: %s%s", function_name(index), buf);
}

void reject(const uint32_t index, const char* reason)
{
	// Rejections are always logged when tracing; with strict validation
	// they are also logged at warning level.
	if (state.trace || state.strict) {
		LOG_WARNING("VBEAF: %s rejected: %s", function_name(index), reason);
	}
}

// The first argument of every device function must be the driver structure
// that InitDriver relocated.
bool check_dc(const uint32_t index, const CallArgs& args)
{
	if (!state.initialized) {
		reject(index, "driver not initialized");
		return false;
	}
	if (args.u32(0) != state.dc_near || SegPhys(ds) + args.u32(0) != state.dc_linear) {
		reject(index, "foreign driver structure pointer");
		return false;
	}
	return true;
}

const ModeDesc* find_mode(const uint16_t id)
{
	for (const auto& m : state.modes) {
		if (m.id == id) {
			return &m;
		}
	}
	return nullptr;
}

// Drawing surface: video memory from the active buffer's origin to the end,
// so that off-screen memory is addressable below the buffers.
Surface current_surface()
{
	Surface s = {};
	if (!state.mode) {
		return s;
	}
	const uint32_t origin_line = state.active_buffer * state.buffer_lines;
	const size_t origin = static_cast<size_t>(origin_line) * state.mode->pitch;
	if (origin_line >= state.total_lines || origin >= usable_vmem()) {
		return s;
	}
	s.mem             = vga.mem.linear + origin;
	s.mem_size        = usable_vmem() - origin;
	s.pitch           = state.mode->pitch;
	s.width           = state.mode->width;
	s.height          = static_cast<uint16_t>(
                std::min<uint32_t>(state.total_lines - origin_line, 0xffff));
	s.bytes_per_pixel = static_cast<uint8_t>(state.mode->bits_per_pixel / 8);
	return s;
}

void write_dc32(const uint32_t offset, const uint32_t value)
{
	mem_writed(state.dc_linear + offset, value);
}

// Publishes the active buffer's origin and off-screen range in the driver
// structure. Off-screen Y coordinates are relative to the active buffer.
void write_buffer_fields()
{
	const auto pitch       = state.mode->pitch;
	const auto origin_line = state.active_buffer * state.buffer_lines;
	const auto used_lines  = state.num_buffers * state.buffer_lines;
	write_dc32(offsetof(DriverHeader, BufferEndX), state.mode->width - 1u);
	write_dc32(offsetof(DriverHeader, BufferEndY), state.buffer_lines - 1);
	write_dc32(offsetof(DriverHeader, OriginOffset), origin_line * pitch);
	if (state.total_lines > used_lines) {
		write_dc32(offsetof(DriverHeader, OffscreenOffset), used_lines * pitch);
		write_dc32(offsetof(DriverHeader, OffscreenStartY), used_lines - origin_line);
		write_dc32(offsetof(DriverHeader, OffscreenEndY),
		           state.total_lines - 1 - origin_line);
	} else {
		write_dc32(offsetof(DriverHeader, OffscreenOffset), 0);
		write_dc32(offsetof(DriverHeader, OffscreenStartY), 0);
		write_dc32(offsetof(DriverHeader, OffscreenEndY), 0);
	}
}

// Programs the CRTC start address for a buffer plus the display start
// within it. Returns false, changing nothing, if the visible area would
// extend past video memory.
bool apply_display_start(const uint32_t buffer, const int32_t x, const int32_t y)
{
	if (x < 0 || y < 0 || x >= state.mode->width) {
		return false;
	}
	const uint64_t line = static_cast<uint64_t>(buffer) * state.buffer_lines +
	                      static_cast<uint64_t>(y);
	if (line + state.mode->height > state.total_lines || line > 0xffff) {
		return false;
	}
	// The VESA routine's retrace wait runs real-mode code, which is not
	// possible from inside this call; waitVRT is handled by wait_for_latch.
	VESA_SetDisplayStart(static_cast<uint16_t>(x), static_cast<uint16_t>(line), false);
	return true;
}

// Length of the callback instruction (FE 38 nn nn) in every stub.
constexpr uint32_t CallbackInsnSize = 4;

// Makes the client execute the stub's callback instruction again, without
// using up host time: the rest of the CPU slice is given up, as HLT does.
// Interrupts are serviced between the repetitions.
void repeat_call(const uint32_t index)
{
	reg_eip -= CallbackInsnSize;
	reg_eax = index;
	CPU_IODelayRemoved += CPU_Cycles;
	CPU_Cycles = 0;
}

// waitVRT: DOSBox latches the display start once per frame, at the start
// of vertical retrace. Wait until the latch after the change has happened,
// so the client never draws into a buffer that is still being displayed.
void wait_for_latch(const uint32_t index)
{
	const auto& d   = vga.draw.delay;
	const auto now  = PIC_FullIndex();
	if (d.vtotal <= 0.0) {
		return;
	}
	auto target = d.framestart + d.vrstart;
	while (target <= now) {
		target += d.vtotal;
	}
	state.vsync_wait   = true;
	state.vsync_fn     = index;
	state.vsync_esp    = reg_esp;
	state.vsync_target = target;
	repeat_call(index);
}

// Continues a pending wait. Returns true if this callback was a repetition
// of the waiting call (finished or not), false otherwise.
bool continue_wait(const uint32_t index)
{
	if (!state.vsync_wait) {
		return false;
	}
	if (index != state.vsync_fn || reg_esp != state.vsync_esp) {
		state.vsync_wait = false; // a different call; abandon the wait
		return false;
	}
	if (PIC_FullIndex() < state.vsync_target) {
		repeat_call(index);
	} else {
		state.vsync_wait = false;
	}
	return true;
}

// --- Entry points ---------------------------------------------------------

void init_driver()
{
	const uint32_t dc = reg_ebx;
	PhysPt linear     = 0;
	if (!ds_range(dc, sizeof(DriverHeader), linear)) {
		reject(EntryInitDriver, "driver structure outside DS");
		reg_eax = static_cast<uint32_t>(-1);
		return;
	}
	char sig[10] = {};
	for (int i = 0; i < 9; ++i) {
		sig[i] = static_cast<char>(mem_readb(linear + i));
	}
	if (strcmp(sig, Signature) != 0) {
		reject(EntryInitDriver, "EBX does not point to VBEAF.DRV");
		reg_eax = static_cast<uint32_t>(-1);
		return;
	}

	state.dc_near     = dc;
	state.dc_linear   = linear;
	state.initialized = true;
	state.mode        = nullptr;

	// Relocate the mode list and the implemented device functions. The
	// client calls them through CS, which has the same base as DS in the
	// flat 32-bit model this driver supports.
	write_dc32(offsetof(DriverHeader, AvailableModes),
	           dc + state.layout.mode_list_offset);
	for (size_t i = 0; i < NumDeviceFunctions; ++i) {
		write_dc32(device_function_offset(static_cast<Fn>(i)), 0);
	}
	for (const auto fn : implemented_functions) {
		write_dc32(device_function_offset(fn),
		           dc + stub_offset(state.layout, static_cast<uint32_t>(fn)));
	}
	if (state.hwcursor) {
		for (const auto fn : cursor_functions) {
			write_dc32(device_function_offset(fn),
			           dc + stub_offset(state.layout, static_cast<uint32_t>(fn)));
		}
	}
	trace(EntryInitDriver, "(dc=%08x) -> 0", dc);
	reg_eax = 0;
}

// --- Device functions -----------------------------------------------------

void get_video_mode_info(const CallArgs& args)
{
	constexpr auto index = static_cast<uint32_t>(Fn::GetVideoModeInfo);
	const auto id        = static_cast<uint16_t>(args.u32(1) & 0xffff);
	const auto* mode     = find_mode(id);
	PhysPt out           = 0;
	if (!mode || !ds_range(args.u32(2), sizeof(ModeInfo), out)) {
		trace(index, "(mode=%03x) -> -1", id);
		reg_eax = static_cast<uint32_t>(-1);
		return;
	}
	const auto info = make_mode_info(*mode);
	MEM_BlockWrite(out, &info, sizeof(info));
	trace(index, "(mode=%03x) -> 0", id);
	reg_eax = 0;
}

void set_video_mode(const CallArgs& args)
{
	constexpr auto index = static_cast<uint32_t>(Fn::SetVideoMode);
	const auto raw       = static_cast<uint16_t>(args.u32(1) & 0xffff);
	const auto virtual_x = args.s32(2);
	const auto virtual_y = args.s32(3);
	const auto bpl_ptr   = args.u32(4);
	const auto buffers   = args.s32(5);
	const auto crtc      = args.u32(6);

	auto fail = [&](const char* reason) {
		reject(index, reason);
		trace(index, "(mode=%04x, v=%dx%d, buffers=%d) -> -1",
		      raw, virtual_x, virtual_y, buffers);
		reg_eax = static_cast<uint32_t>(-1);
	};

	const auto* mode = find_mode(raw & ModeNumberMask);
	if (!mode) {
		return fail("unknown mode");
	}
	// The scan line length is fixed (no wide virtual screens); a virtual
	// screen only adds lines. Buffers and off-screen memory share video
	// memory.
	const uint32_t total_lines = usable_vmem() / mode->pitch;
	uint32_t buffer_lines      = mode->height;
	if (raw & ModeFlagVirtualScroll) {
		if (virtual_x > mode->width) {
			return fail("wide virtual screens not supported");
		}
		if (virtual_y > 0xffff) {
			return fail("virtual height out of range");
		}
		buffer_lines = std::max<uint32_t>(buffer_lines,
		                                  static_cast<uint32_t>(
		                                          std::max(virtual_y, 0)));
	}
	if (buffers < 1 || buffers > mode->max_buffers) {
		return fail("invalid number of buffers");
	}
	if (static_cast<uint64_t>(buffers) * buffer_lines > total_lines) {
		return fail("buffers do not fit in video memory");
	}
	if (crtc != 0) {
		return fail("custom CRTC timings not supported");
	}
	PhysPt bpl_out = 0;
	if (bpl_ptr && !ds_range(bpl_ptr, 4, bpl_out)) {
		return fail("bytesPerLine pointer outside DS");
	}

	const uint16_t bios_mode = mode->id |
	                           ((raw & ModeFlagDontClear) ? 0x8000 : 0);
	if (!INT10_SetVideoMode(bios_mode)) {
		return fail("mode set failed");
	}

	state.mode           = mode;
	state.clip           = {0, 0, mode->width - 1, mode->height - 1};
	state.fore_mix       = Mix::Replace;
	state.back_mix       = Mix::Replace;
	state.total_lines    = total_lines;
	state.buffer_lines   = buffer_lines;
	state.num_buffers    = static_cast<uint32_t>(buffers);
	state.active_buffer  = 0;
	state.visible_buffer = 0;
	state.display_x      = 0;
	state.display_y      = 0;
	state.cursor_visible = false;
	update_cursor();

	if (bpl_ptr) {
		mem_writed(bpl_out, mode->pitch);
	}
	write_buffer_fields();

	trace(index, "(mode=%04x, v=%dx%d, buffers=%d) -> 0, pitch=%u, lines=%u/%u",
	      raw, virtual_x, virtual_y, buffers, mode->pitch, buffer_lines, total_lines);
	reg_eax = 0;
}

// Shows or hides the S3 cursor overlay according to the cursor state.
void update_cursor()
{
	auto& hgc = vga.s3.hgc;
	if (!state.hwcursor) {
		return;
	}
	CursorPlacement place = {};
	if (state.mode && state.cursor_visible) {
		place = place_cursor(state.cursor_x, state.cursor_y,
		                     state.cursor_hot_x, state.cursor_hot_y,
		                     state.mode->width, state.mode->height);
	}
	const bool show = place.visible;
	if (show) {
		const uint32_t offset = usable_vmem();
		memcpy(vga.mem.linear + offset, state.cursor_pattern.data(),
		       state.cursor_pattern.size());
		hgc.startaddr = static_cast<uint16_t>(offset >> 10);
		hgc.originx   = place.origin_x;
		hgc.originy   = place.origin_y;
		hgc.posx      = place.pattern_x;
		hgc.posy      = place.pattern_y;

		// Foreground as set; background black (palette entry 0 at 8 bpp),
		// both in the mode's pixel format, least significant byte first.
		const auto bpp = state.mode->bits_per_pixel;
		const auto fore = cursor_color(bpp, state.cursor_rgb[0],
		                               state.cursor_rgb[1], state.cursor_rgb[2]);
		for (size_t i = 0; i < 4; ++i) {
			hgc.forestack[i] = static_cast<uint8_t>(fore >> (8 * i));
			hgc.backstack[i] = 0;
		}
	}
	const uint8_t mode = show ? (hgc.curmode | 0x01) : (hgc.curmode & ~0x01);
	if (mode != hgc.curmode) {
		hgc.curmode = mode;
		(void)VGA_ActivateHardwareCursor();
	}
}

void set_cursor(const CallArgs& args)
{
	constexpr auto index = static_cast<uint32_t>(Fn::SetCursor);
	const auto ptr       = args.u32(1);
	PhysPt linear        = 0;
	if (!ds_range(ptr, static_cast<uint32_t>(AfCursorBytes), linear)) {
		reject(index, "cursor outside DS");
		trace(index, "(cursor=%08x) -> rejected", ptr);
		return;
	}
	std::array<uint8_t, AfCursorBytes> data = {};
	MEM_BlockRead(linear, data.data(), data.size());
	const auto hot = [&](const size_t o) {
		return static_cast<uint32_t>(data[o]) | data[o + 1] << 8 |
		       data[o + 2] << 16 | static_cast<uint32_t>(data[o + 3]) << 24;
	};
	const auto hot_x = hot(CursorSize * 8);
	const auto hot_y = hot(CursorSize * 8 + 4);
	if (hot_x >= static_cast<uint32_t>(CursorSize) ||
	    hot_y >= static_cast<uint32_t>(CursorSize)) {
		reject(index, "hotspot outside the 32x32 cursor");
		trace(index, "(cursor=%08x, hot=%u,%u) -> rejected", ptr, hot_x, hot_y);
		return;
	}
	state.cursor_pattern = build_cursor_pattern(data.data());
	state.cursor_hot_x   = hot_x;
	state.cursor_hot_y   = hot_y;
	update_cursor();
	trace(index, "(cursor=%08x, hot=%u,%u)", ptr, hot_x, hot_y);
}

void set_cursor_pos(const CallArgs& args)
{
	state.cursor_x = args.s32(1);
	state.cursor_y = args.s32(2);
	update_cursor();
	trace(static_cast<uint32_t>(Fn::SetCursorPos), "(%d,%d)", state.cursor_x,
	      state.cursor_y);
}

void set_cursor_color(const CallArgs& args)
{
	// unsigned char arguments, passed as 32-bit stack slots
	state.cursor_rgb[0]    = static_cast<uint8_t>(args.u32(1));
	state.cursor_rgb[1]    = static_cast<uint8_t>(args.u32(2));
	state.cursor_rgb[2]    = static_cast<uint8_t>(args.u32(3));
	state.cursor_color_set = true;
	update_cursor();
	trace(static_cast<uint32_t>(Fn::SetCursorColor), "(%u,%u,%u)",
	      state.cursor_rgb[0], state.cursor_rgb[1], state.cursor_rgb[2]);
}

void show_cursor(const CallArgs& args)
{
	const auto visible   = args.s32(1);
	state.cursor_visible = visible != 0;
	update_cursor();
	trace(static_cast<uint32_t>(Fn::ShowCursor), "(visible=%d)", visible);
}

void restore_text_mode()
{
	state.cursor_visible = false;
	state.mode           = nullptr;
	update_cursor();
	INT10_SetVideoMode(0x03);
	trace(static_cast<uint32_t>(Fn::RestoreTextMode), "()");
}

void set_display_start(const CallArgs& args)
{
	constexpr auto index = static_cast<uint32_t>(Fn::SetDisplayStart);
	const auto x         = args.s32(1);
	const auto y         = args.s32(2);
	if (!state.mode) {
		reject(index, "no mode set");
	} else if (!apply_display_start(state.visible_buffer, x, y)) {
		reject(index, "display start outside video memory");
	} else {
		state.display_x = x;
		state.display_y = y;
		if (args.s32(3)) {
			wait_for_latch(index);
		}
	}
	trace(index, "(x=%d, y=%d, waitVRT=%d)", x, y, args.s32(3));
}

void set_active_buffer(const CallArgs& args)
{
	constexpr auto index = static_cast<uint32_t>(Fn::SetActiveBuffer);
	const auto buffer    = args.s32(1);
	if (!state.mode) {
		reject(index, "no mode set");
	} else if (buffer < 0 || static_cast<uint32_t>(buffer) >= state.num_buffers) {
		reject(index, "invalid buffer index");
	} else {
		state.active_buffer = static_cast<uint32_t>(buffer);
		write_buffer_fields();
	}
	trace(index, "(index=%d)", buffer);
}

void set_visible_buffer(const CallArgs& args)
{
	constexpr auto index = static_cast<uint32_t>(Fn::SetVisibleBuffer);
	const auto buffer    = args.s32(1);
	if (!state.mode) {
		reject(index, "no mode set");
	} else if (buffer < 0 || static_cast<uint32_t>(buffer) >= state.num_buffers) {
		reject(index, "invalid buffer index");
	} else if (!apply_display_start(static_cast<uint32_t>(buffer),
	                                state.display_x, state.display_y)) {
		reject(index, "display start outside video memory");
	} else {
		state.visible_buffer = static_cast<uint32_t>(buffer);
		if (args.s32(2)) {
			wait_for_latch(index);
		}
	}
	trace(index, "(index=%d, waitVRT=%d)", buffer, args.s32(2));
}

void set_palette_data(const CallArgs& args)
{
	constexpr auto index = static_cast<uint32_t>(Fn::SetPaletteData);
	const auto pal       = args.u32(1);
	const auto num       = args.s32(2);
	const auto first     = args.s32(3);
	PhysPt in            = 0;
	if (num <= 0 || first < 0 || first + num > 256 ||
	    !ds_range(pal, static_cast<uint32_t>(num) * 4, in)) {
		reject(index, "invalid palette range");
		return;
	}
	// AF_PALETTE is blue, green, red, alpha with 8-bit components; the
	// emulated DAC is 6-bit.
	IO_Write(0x3c8, static_cast<uint8_t>(first));
	for (int i = 0; i < num; ++i) {
		const auto entry = in + 4 * static_cast<PhysPt>(i);
		IO_Write(0x3c9, mem_readb(entry + 2) >> 2);
		IO_Write(0x3c9, mem_readb(entry + 1) >> 2);
		IO_Write(0x3c9, mem_readb(entry + 0) >> 2);
	}
	trace(index, "(num=%d, index=%d)", num, first);
}

void set_bank(const CallArgs& args)
{
	const auto bank = args.s32(1);
	if (bank < 0 || bank > 0xff || VESA_SetCPUWindow(0, static_cast<uint8_t>(bank)) != 0x00) {
		reject(static_cast<uint32_t>(Fn::SetBank), "invalid bank");
	}
	trace(static_cast<uint32_t>(Fn::SetBank), "(bank=%d)", bank);
}

void set_mix(const CallArgs& args)
{
	constexpr auto index = static_cast<uint32_t>(Fn::SetMix);
	const auto fore      = args.u32(1);
	const auto back      = args.u32(2);
	if (!is_valid_mix(fore) || !is_valid_mix(back)) {
		reject(index, "unsupported mix");
	} else {
		state.fore_mix = static_cast<Mix>(fore);
		state.back_mix = static_cast<Mix>(back);
	}
	trace(index, "(fore=%u, back=%u)", fore, back);
}

void set_clip_rect(const CallArgs& args)
{
	state.clip = {args.s32(1), args.s32(2), args.s32(3), args.s32(4)};
	trace(static_cast<uint32_t>(Fn::SetClipRect),
	      "(%d,%d)-(%d,%d)",
	      state.clip.min_x,
	      state.clip.min_y,
	      state.clip.max_x,
	      state.clip.max_y);
}

void draw_rect(const CallArgs& args)
{
	constexpr auto index = static_cast<uint32_t>(Fn::DrawRect);
	const auto color     = args.u32(1);
	const auto left      = args.s32(2);
	const auto top       = args.s32(3);
	const auto width     = args.s32(4);
	const auto height    = args.s32(5);
	if (!state.mode) {
		reject(index, "no mode set");
		return;
	}
	const auto result = fill_rect(current_surface(), state.clip, left, top,
	                              width, height, color, state.fore_mix);
	if (result == DrawResult::Rejected) {
		reject(index, "outside video memory");
	}
	trace(index,
	      "(color=%x, %d,%d %dx%d, mix=%u) -> %s",
	      color,
	      left,
	      top,
	      width,
	      height,
	      static_cast<unsigned>(state.fore_mix),
	      to_string(result));
}

void draw_scan(const CallArgs& args)
{
	constexpr auto index = static_cast<uint32_t>(Fn::DrawScan);
	const auto color     = args.u32(1);
	const auto y         = args.s32(2);
	const auto x1        = args.s32(3);
	const auto x2        = args.s32(4);
	if (!state.mode) {
		reject(index, "no mode set");
		return;
	}
	const auto result = VbeAf::draw_scan(current_surface(), state.clip, y, x1,
	                                     x2, color, state.fore_mix);
	if (result == DrawResult::Rejected) {
		reject(index, "outside video memory");
	}
	trace(index, "(color=%x, y=%d, x=%d..%d) -> %s", color, y, x1, x2,
	      to_string(result));
}

void draw_line(const CallArgs& args)
{
	constexpr auto index = static_cast<uint32_t>(Fn::DrawLine);
	const auto color     = args.u32(1);
	const auto x1        = args.s32(2);
	const auto y1        = args.s32(3);
	const auto x2        = args.s32(4);
	const auto y2        = args.s32(5);
	if (!state.mode) {
		reject(index, "no mode set");
		return;
	}
	const auto result = VbeAf::draw_line(current_surface(), state.clip, x1, y1,
	                                     x2, y2, color, state.fore_mix);
	if (result == DrawResult::Rejected) {
		reject(index, "outside video memory");
	}
	trace(index, "(color=%x, %d.%04x,%d.%04x - %d.%04x,%d.%04x) -> %s", color,
	      x1 >> 16, x1 & 0xffff, y1 >> 16, y1 & 0xffff, x2 >> 16,
	      x2 & 0xffff, y2 >> 16, y2 & 0xffff, to_string(result));
}

// The op argument of the blit functions is a mix.
bool blit_mix(const uint32_t index, const uint32_t op, Mix& mix)
{
	if (!is_valid_mix(op)) {
		reject(index, "unsupported mix");
		return false;
	}
	mix = static_cast<Mix>(op);
	return true;
}

// Reads rows [first_row, first_row + rows) of a client image into out,
// row_bytes from each, starting skip_bytes into the row. Every row must lie
// inside DS; nothing is read otherwise.
bool read_client_rows(const uint32_t addr, const uint32_t pitch,
                      const int32_t first_row, const int32_t rows,
                      const uint64_t skip_bytes, const uint32_t row_bytes,
                      std::vector<uint8_t>& out)
{
	std::vector<PhysPt> linear(static_cast<size_t>(rows));
	for (int32_t row = 0; row < rows; ++row) {
		const uint64_t offset = static_cast<uint64_t>(addr) +
		                        static_cast<uint64_t>(first_row + row) * pitch +
		                        skip_bytes;
		if (offset > UINT32_MAX ||
		    !ds_range(static_cast<uint32_t>(offset), row_bytes,
		              linear[static_cast<size_t>(row)])) {
			return false;
		}
	}
	out.resize(static_cast<size_t>(row_bytes) * static_cast<size_t>(rows));
	for (int32_t row = 0; row < rows; ++row) {
		MEM_BlockRead(linear[static_cast<size_t>(row)],
		              out.data() + static_cast<size_t>(row) * row_bytes,
		              row_bytes);
	}
	return true;
}

// BitBlt and SrcTransBlt: copy within video memory.
void bit_blt(const CallArgs& args, const Fn fn)
{
	const auto index    = static_cast<uint32_t>(fn);
	const auto left     = args.s32(1);
	const auto top      = args.s32(2);
	const auto width    = args.s32(3);
	const auto height   = args.s32(4);
	const auto dst_left = args.s32(5);
	const auto dst_top  = args.s32(6);
	const auto op       = args.u32(7);
	const auto transparent = (fn == Fn::SrcTransBlt)
	                               ? std::optional<uint32_t>(args.u32(8))
	                               : std::nullopt;
	Mix mix = Mix::Replace;
	if (!state.mode) {
		reject(index, "no mode set");
		return;
	}
	if (!blit_mix(index, op, mix)) {
		return;
	}
	const auto result = blit_rect(current_surface(), state.clip, left, top, width,
	                              height, dst_left, dst_top, mix, transparent);
	if (result == DrawResult::Rejected) {
		reject(index, "source or destination outside video memory");
	}
	trace(index, "(%d,%d %dx%d -> %d,%d, op=%u, key=%x) -> %s", left, top,
	      width, height, dst_left, dst_top, op, transparent.value_or(0),
	      to_string(result));
}

// BitBltSys and SrcTransBltSys: copy from client memory.
void bit_blt_sys(const CallArgs& args, const Fn fn)
{
	const auto index     = static_cast<uint32_t>(fn);
	const auto src_addr  = args.u32(1);
	const auto src_pitch = args.s32(2);
	const auto src_left  = args.s32(3);
	const auto src_top   = args.s32(4);
	const auto width     = args.s32(5);
	const auto height    = args.s32(6);
	const auto dst_left  = args.s32(7);
	const auto dst_top   = args.s32(8);
	const auto op        = args.u32(9);
	const auto transparent = (fn == Fn::SrcTransBltSys)
	                               ? std::optional<uint32_t>(args.u32(10))
	                               : std::nullopt;
	Mix mix = Mix::Replace;

	auto done = [&](const char* result) {
		trace(index,
		      "(src=%08x pitch=%d, %d,%d %dx%d -> %d,%d, op=%u, key=%x) -> %s",
		      src_addr, src_pitch, src_left, src_top, width, height, dst_left,
		      dst_top, op, transparent.value_or(0), result);
	};
	if (!state.mode) {
		reject(index, "no mode set");
		return done("rejected");
	}
	if (!blit_mix(index, op, mix)) {
		return done("rejected");
	}
	if (src_pitch <= 0 || src_left < 0 || src_top < 0) {
		reject(index, "invalid source pitch or position");
		return done("rejected");
	}

	// Clip the destination first; only the matching part of the source
	// is read, and every row of it must lie inside DS.
	const auto surface = current_surface();
	BlitRect r         = {};
	const auto clipped = clip_blit(surface, state.clip, src_left, src_top,
	                               width, height, dst_left, dst_top, r);
	if (clipped == DrawResult::Empty || clipped == DrawResult::Rejected) {
		if (clipped == DrawResult::Rejected) {
			reject(index, "destination outside video memory");
		}
		return done(to_string(clipped));
	}
	const auto bpp       = surface.bytes_per_pixel;
	const auto row_bytes = static_cast<uint32_t>(r.width) * bpp;
	thread_local std::vector<uint8_t> image;
	if (!read_client_rows(src_addr, static_cast<uint32_t>(src_pitch), r.src_y,
	                      r.height, static_cast<uint64_t>(r.src_x) * bpp,
	                      row_bytes, image)) {
		reject(index, "source outside DS");
		return done("rejected");
	}
	const auto written = put_image(surface, image.data(), row_bytes, r, mix,
	                               transparent);
	if (written == DrawResult::Rejected) {
		reject(index, "destination outside video memory");
	}
	done(to_string(written == DrawResult::Drawn ? clipped : written));
}

// PutMonoImage: 1 bpp image from client memory, e.g. a glyph.
void put_mono(const CallArgs& args)
{
	constexpr auto index = static_cast<uint32_t>(Fn::PutMonoImage);
	const auto fore       = args.u32(1);
	const auto back       = args.u32(2);
	const auto dst_x      = args.s32(3);
	const auto dst_y      = args.s32(4);
	const auto byte_width = args.s32(5);
	const auto src_x      = args.s32(6);
	const auto src_y      = args.s32(7);
	const auto width      = args.s32(8);
	const auto height     = args.s32(9);
	const auto image_addr = args.u32(10);

	auto done = [&](const char* result) {
		trace(index,
		      "(fore=%x back=%x, image=%08x bytes=%d, %d,%d %dx%d -> %d,%d, "
		      "mix=%u/%u) -> %s",
		      fore, back, image_addr, byte_width, src_x, src_y, width, height,
		      dst_x, dst_y, static_cast<unsigned>(state.fore_mix),
		      static_cast<unsigned>(state.back_mix), result);
	};
	if (!state.mode) {
		reject(index, "no mode set");
		return done("rejected");
	}
	if (byte_width <= 0 || src_x < 0 || src_y < 0) {
		reject(index, "invalid image layout");
		return done("rejected");
	}
	if (width > 0 && static_cast<int64_t>(src_x) + width >
	                         static_cast<int64_t>(byte_width) * 8) {
		reject(index, "image wider than byteWidth");
		return done("rejected");
	}

	const auto surface = current_surface();
	BlitRect r         = {};
	const auto clipped = clip_blit(surface, state.clip, src_x, src_y, width,
	                               height, dst_x, dst_y, r);
	if (clipped == DrawResult::Empty || clipped == DrawResult::Rejected) {
		if (clipped == DrawResult::Rejected) {
			reject(index, "destination outside video memory");
		}
		return done(to_string(clipped));
	}
	// Only the bytes holding the clipped columns are read.
	const auto first_byte = static_cast<uint32_t>(r.src_x) >> 3;
	const auto last_byte  = static_cast<uint32_t>(r.src_x + r.width - 1) >> 3;
	const auto span       = last_byte - first_byte + 1;
	thread_local std::vector<uint8_t> bits;
	if (!read_client_rows(image_addr, static_cast<uint32_t>(byte_width), r.src_y,
	                      r.height, first_byte, span, bits)) {
		reject(index, "image outside DS");
		return done("rejected");
	}
	const auto written = put_mono_image(surface, bits.data(), span,
	                                    static_cast<uint32_t>(r.src_x) & 7, r,
	                                    fore, state.fore_mix, back,
	                                    state.back_mix);
	if (written == DrawResult::Rejected) {
		reject(index, "destination outside video memory");
	}
	done(to_string(written == DrawResult::Drawn ? clipped : written));
}

Bitu vbeaf_callback()
{
	const uint32_t index = reg_eax;

	if (index == EntryPlugAndPlayInit) {
		trace(index, "() -> 0");
		reg_eax = 0;
		return CBRET_NONE;
	}
	if (index == EntryInitDriver) {
		init_driver();
		return CBRET_NONE;
	}
	if (index >= NumDeviceFunctions) {
		reject(index, "invalid function index");
		reg_eax = static_cast<uint32_t>(-1);
		return CBRET_NONE;
	}

	if (continue_wait(index)) {
		return CBRET_NONE;
	}

	const CallArgs args;
	const auto fn = static_cast<Fn>(index);

	// Functions returning a value default to failure.
	reg_eax = static_cast<uint32_t>(-1);
	if (!check_dc(index, args)) {
		return CBRET_NONE;
	}
	reg_eax = 0;

	switch (fn) {
	case Fn::GetVideoModeInfo: get_video_mode_info(args); break;
	case Fn::SetVideoMode: set_video_mode(args); break;
	case Fn::RestoreTextMode: restore_text_mode(); break;
	case Fn::SetDisplayStart: set_display_start(args); break;
	case Fn::SetActiveBuffer: set_active_buffer(args); break;
	case Fn::SetVisibleBuffer: set_visible_buffer(args); break;
	case Fn::GetDisplayStartStatus:
		trace(index, "() -> 1");
		reg_eax = 1;
		break;
	case Fn::SetPaletteData: set_palette_data(args); break;
	case Fn::SetBank: set_bank(args); break;
	case Fn::WaitTillIdle:
	case Fn::EnableDirectAccess:
	case Fn::DisableDirectAccess:
		// Drawing is synchronous; nothing to wait for.
		trace(index, "()");
		break;
	case Fn::SetMix: set_mix(args); break;
	case Fn::SetClipRect: set_clip_rect(args); break;
	case Fn::DrawScan: draw_scan(args); break;
	case Fn::DrawRect: draw_rect(args); break;
	case Fn::DrawLine: draw_line(args); break;
	case Fn::PutMonoImage: put_mono(args); break;
	case Fn::BitBlt:
	case Fn::SrcTransBlt: bit_blt(args, fn); break;
	case Fn::BitBltSys:
	case Fn::SrcTransBltSys: bit_blt_sys(args, fn); break;
	case Fn::SetCursor: set_cursor(args); break;
	case Fn::SetCursorPos: set_cursor_pos(args); break;
	case Fn::SetCursorColor: set_cursor_color(args); break;
	case Fn::ShowCursor: show_cursor(args); break;
	default:
		// Not relocated by InitDriver, so a well-behaved client never
		// gets here.
		reject(index, "function not implemented");
		reg_eax = static_cast<uint32_t>(-1);
		break;
	}
	return CBRET_NONE;
}

std::vector<ModeDesc> collect_modes(const bool accel2d, const bool hwcursor)
{
	std::vector<ModeDesc> modes;
	for (const auto id : candidate_modes) {
		if (svga.accepts_mode && !svga.accepts_mode(id)) {
			continue;
		}
		const auto it = std::find_if(ModeList_VGA.begin(),
		                             ModeList_VGA.end(),
		                             [id](const VideoModeBlock& b) {
			                             return b.mode == id;
		                             });
		if (it == ModeList_VGA.end()) {
			continue;
		}
		ModeDesc m = {};
		m.id       = id;
		m.width    = it->swidth;
		m.height   = it->sheight;
		switch (it->type) {
		case M_LIN8: m.bits_per_pixel = 8; break;
		case M_LIN16: m.bits_per_pixel = 16; break;
		case M_LIN32: m.bits_per_pixel = 32; break;
		default: continue;
		}
		m.pitch = static_cast<uint32_t>(m.width) * (m.bits_per_pixel / 8);
		const uint32_t buffers = usable_vmem(hwcursor) / (m.pitch * m.height);
		if (buffers == 0) {
			continue;
		}
		m.max_buffers = static_cast<uint16_t>(std::min<uint32_t>(buffers, 0xffff));
		m.attributes = static_cast<uint32_t>(HaveVirtualScroll) |
		               HaveBankedBuffer | HaveLinearBuffer;
		if (buffers > 1) {
			m.attributes |= HaveMultiBuffer;
		}
		if (accel2d) {
			m.attributes |= HaveAccel2D;
		}
		if (hwcursor) {
			m.attributes |= HaveHWCursor;
		}
		modes.push_back(m);
	}
	return modes;
}

} // namespace

void VBEAF_Init(Section* sec)
{
	assert(sec);
	const auto* conf = static_cast<Section_prop*>(sec);

	state = {};
	if (!conf->Get_bool("enabled")) {
		return;
	}
	if (!IS_VGA_ARCH || svgaCard != SVGA_S3Trio) {
		LOG_WARNING("VBEAF: Requires 'machine = svga_s3'; VBE/AF disabled");
		return;
	}

	state.enabled = true;
	state.trace   = conf->Get_bool("trace");
	state.strict   = conf->Get_bool("strict_validation");
	state.hwcursor = conf->Get_bool("hwcursor");
	state.modes    = collect_modes(conf->Get_bool("accel2d"), state.hwcursor);
	if (state.modes.empty()) {
		LOG_WARNING("VBEAF: No usable video modes; VBE/AF disabled");
		state.enabled = false;
		return;
	}

	state.callback = CALLBACK_Allocate();
	CALLBACK_Setup(state.callback, &vbeaf_callback, CB_RETN, "VBE/AF driver");

	ImageParams params      = {};
	params.modes            = state.modes;
	params.total_memory_kb  = usable_vmem() / 1024;
	params.linear_size_kb   = vga.vmemsize / 1024;
	params.linear_base      = PciGfxLfbBase;
	params.callback_number  = state.callback;
	const auto image        = build_driver_image(params, &state.layout);

	VFILE_Register("VBEAF.DRV", image);
	AUTOEXEC_SetVariable("VBEAF_PATH", "Z:\\");

	LOG_MSG("VBEAF: BaseBox VBE/AF %x.%02x driver on Z:\\VBEAF.DRV, %zu modes, "
	        "%zu functions%s%s%s",
	        Version >> 8,
	        Version & 0xff,
	        state.modes.size(),
	        implemented_functions.size() +
	                (state.hwcursor ? cursor_functions.size() : 0),
	        conf->Get_bool("accel2d") ? "" : ", acceleration masked",
	        state.hwcursor ? "" : ", no hardware cursor",
	        state.trace ? ", tracing" : "");
}
