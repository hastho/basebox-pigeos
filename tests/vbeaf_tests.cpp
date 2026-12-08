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

#include "../include/vbeaf.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <vector>

using namespace VbeAf;

namespace {

uint16_t le16(const std::vector<uint8_t>& v, const size_t at)
{
	return static_cast<uint16_t>(v.at(at) | (v.at(at + 1) << 8));
}

uint32_t le32(const std::vector<uint8_t>& v, const size_t at)
{
	return le16(v, at) | (static_cast<uint32_t>(le16(v, at + 2)) << 16);
}

ImageParams sample_params()
{
	ImageParams p      = {};
	p.modes            = {{0x101, 640, 480, 8, 640, HaveLinearBuffer | HaveAccel2D},
	                      {0x111, 640, 480, 16, 1280, HaveLinearBuffer | HaveAccel2D}};
	p.total_memory_kb  = 4096;
	p.linear_base      = 0xc0000000;
	p.callback_number  = 0x42;
	return p;
}

// --- Driver image ----------------------------------------------------------

TEST(VbeAfImage, HeaderIdentifiesVbeAf20Driver)
{
	const auto image = build_driver_image(sample_params());
	ASSERT_GE(image.size(), sizeof(DriverHeader));
	EXPECT_STREQ(reinterpret_cast<const char*>(image.data()), "VBEAF.DRV");
	EXPECT_EQ(le32(image, offsetof(DriverHeader, Version)), 0x200u);
	const auto* vendor = reinterpret_cast<const char*>(
	        image.data() + offsetof(DriverHeader, OemVendorName));
	EXPECT_STREQ(vendor, "BaseBox");
	// Must not claim to be FreeBE/AF, or clients take the extension path.
	EXPECT_EQ(strstr(vendor, "FreeBE"), nullptr);
}

TEST(VbeAfImage, MemoryAndAttributes)
{
	const auto image = build_driver_image(sample_params());
	EXPECT_EQ(le32(image, offsetof(DriverHeader, TotalMemory)), 4096u);
	EXPECT_EQ(le32(image, offsetof(DriverHeader, LinearSize)), 4096u);
	EXPECT_EQ(le32(image, offsetof(DriverHeader, LinearBasePtr)), 0xc0000000u);
	EXPECT_EQ(le32(image, offsetof(DriverHeader, BankedBasePtr)), 0xa0000u);
	EXPECT_EQ(le32(image, offsetof(DriverHeader, BankSize)), 64u);
	EXPECT_EQ(le32(image, offsetof(DriverHeader, Attributes)),
	          static_cast<uint32_t>(HaveLinearBuffer | HaveAccel2D));
	for (int i = 0; i < 4; ++i) {
		EXPECT_EQ(le32(image, offsetof(DriverHeader, IOMemoryBase) + 4 * i), 0u);
	}
}

TEST(VbeAfImage, ModeListIsTerminated)
{
	ImageLayout layout = {};
	const auto image   = build_driver_image(sample_params(), &layout);
	EXPECT_EQ(le32(image, offsetof(DriverHeader, AvailableModes)),
	          layout.mode_list_offset);
	EXPECT_EQ(le16(image, layout.mode_list_offset), 0x101);
	EXPECT_EQ(le16(image, layout.mode_list_offset + 2), 0x111);
	EXPECT_EQ(le16(image, layout.mode_list_offset + 4), 0xffff);
}

TEST(VbeAfImage, EntryPointsAreOffsetsToStubs)
{
	ImageLayout layout = {};
	const auto image   = build_driver_image(sample_params(), &layout);
	EXPECT_EQ(le32(image, offsetof(DriverHeader, PlugAndPlayInit)),
	          stub_offset(layout, EntryPlugAndPlayInit));
	EXPECT_EQ(le32(image, offsetof(DriverHeader, InitDriver)),
	          stub_offset(layout, EntryInitDriver));
	EXPECT_EQ(le32(image, offsetof(DriverHeader, OemExt)), 0u);
	EXPECT_EQ(image.size(), stub_offset(layout, NumDeviceFunctions + 2));
}

TEST(VbeAfImage, DeviceFunctionsAreNullUntilInitDriver)
{
	const auto image = build_driver_image(sample_params());
	for (size_t i = 0; i < NumDeviceFunctions; ++i) {
		EXPECT_EQ(le32(image, device_function_offset(static_cast<Fn>(i))), 0u)
		        << function_name(static_cast<uint32_t>(i));
	}
}

TEST(VbeAfImage, StubLoadsIndexAndCallsBack)
{
	ImageLayout layout = {};
	const auto image   = build_driver_image(sample_params(), &layout);
	for (uint32_t index : {0u,
	                       static_cast<uint32_t>(Fn::DrawRect),
	                       EntryPlugAndPlayInit,
	                       EntryInitDriver}) {
		const auto at = stub_offset(layout, index);
		EXPECT_EQ(image.at(at), 0xb8);            // mov eax, imm32
		EXPECT_EQ(le32(image, at + 1), index);
		EXPECT_EQ(image.at(at + 5), 0xfe);        // callback opcode
		EXPECT_EQ(image.at(at + 6), 0x38);
		EXPECT_EQ(le16(image, at + 7), 0x42);
		EXPECT_EQ(image.at(at + 9), 0xc3);        // ret
	}
}

TEST(VbeAfImage, KnownFunctionOffsets)
{
	EXPECT_EQ(device_function_offset(Fn::GetVideoModeInfo), 588u);
	EXPECT_EQ(device_function_offset(Fn::DrawRect), 588u + 4 * 33);
	EXPECT_EQ(device_function_offset(Fn::EndVideoFrame), 588u + 4 * 71);
	EXPECT_STREQ(function_name(static_cast<uint32_t>(Fn::DrawRect)), "DrawRect");
	EXPECT_STREQ(function_name(EntryInitDriver), "InitDriver");
}

// --- Hardware cursor -------------------------------------------------------

namespace {

// Pixel (x, y) of an S3 overlay pattern: bit A in bit 0, bit B in bit 1.
int pattern_pixel(const CursorPattern& p, const int x, const int y)
{
	const size_t o   = static_cast<size_t>(y) * 16 + static_cast<size_t>(x / 16) * 4 +
	                   static_cast<size_t>((x % 16) / 8);
	const int bit    = 0x80 >> (x % 8);
	const int a      = (p[o] & bit) ? 1 : 0;
	const int b      = (p[o + 2] & bit) ? 1 : 0;
	return a | (b << 1);
}

constexpr int Foreground  = 0b10;
constexpr int Background  = 0b00;
constexpr int Transparent = 0b01;
constexpr int Inverted    = 0b11;

} // namespace

TEST(VbeAfCursor, EmptyPatternIsTransparent)
{
	const auto p = build_cursor_pattern(nullptr);
	for (int y = 0; y < 64; ++y) {
		for (int x = 0; x < 64; ++x) {
			ASSERT_EQ(pattern_pixel(p, x, y), Transparent) << x << "," << y;
		}
	}
}

TEST(VbeAfCursor, MasksMapToPatternBits)
{
	std::array<uint8_t, AfCursorBytes> c = {};
	uint8_t* xor_mask = c.data();
	uint8_t* and_mask = c.data() + 32 * 4;
	// Row 0: pixel 0 foreground, 1 background, 2 inverted, 3 transparent
	and_mask[0] = 0xc0; // 1100 0000
	xor_mask[0] = 0xa0; // 1010 0000
	// Row 5: pixel 31 (last byte, lowest bit) foreground
	and_mask[5 * 4 + 3] = 0x01;
	xor_mask[5 * 4 + 3] = 0x01;
	// Row 31: pixel 16 (third byte, highest bit) background
	and_mask[31 * 4 + 2] = 0x80;

	const auto p = build_cursor_pattern(c.data());
	EXPECT_EQ(pattern_pixel(p, 0, 0), Foreground);
	EXPECT_EQ(pattern_pixel(p, 1, 0), Background);
	EXPECT_EQ(pattern_pixel(p, 2, 0), Inverted);
	EXPECT_EQ(pattern_pixel(p, 3, 0), Transparent);
	EXPECT_EQ(pattern_pixel(p, 31, 5), Foreground);
	EXPECT_EQ(pattern_pixel(p, 30, 5), Transparent);
	EXPECT_EQ(pattern_pixel(p, 16, 31), Background);
	EXPECT_EQ(pattern_pixel(p, 15, 31), Transparent);
	// Outside the 32x32 image
	EXPECT_EQ(pattern_pixel(p, 32, 0), Transparent);
	EXPECT_EQ(pattern_pixel(p, 0, 32), Transparent);
	EXPECT_EQ(pattern_pixel(p, 63, 63), Transparent);
}

TEST(VbeAfCursor, PlacementOnScreenAndAtEdges)
{
	// Fully on screen; the hotspot is subtracted
	auto p = place_cursor(100, 50, 3, 4, 640, 480);
	EXPECT_TRUE(p.visible);
	EXPECT_EQ(p.origin_x, 97);
	EXPECT_EQ(p.origin_y, 46);
	EXPECT_EQ(p.pattern_x, 0);
	EXPECT_EQ(p.pattern_y, 0);

	// Partly off the left and top: the pattern is cut, not clamped
	p = place_cursor(5, 2, 10, 12, 640, 480);
	EXPECT_TRUE(p.visible);
	EXPECT_EQ(p.origin_x, 0);
	EXPECT_EQ(p.origin_y, 0);
	EXPECT_EQ(p.pattern_x, 5);
	EXPECT_EQ(p.pattern_y, 10);

	// Partly off the right and bottom: the overlay clips there itself
	p = place_cursor(639, 479, 0, 0, 640, 480);
	EXPECT_TRUE(p.visible);
	EXPECT_EQ(p.origin_x, 639);
	EXPECT_EQ(p.origin_y, 479);

	// Last pixel column of the image just on screen at the left
	p = place_cursor(-31, 0, 0, 0, 640, 480);
	EXPECT_TRUE(p.visible);
	EXPECT_EQ(p.pattern_x, 31);

	// Entirely off screen on each side
	EXPECT_FALSE(place_cursor(-32, 0, 0, 0, 640, 480).visible);
	EXPECT_FALSE(place_cursor(0, -32, 0, 0, 640, 480).visible);
	EXPECT_FALSE(place_cursor(640, 0, 0, 0, 640, 480).visible);
	EXPECT_FALSE(place_cursor(0, 480, 0, 0, 640, 480).visible);
	EXPECT_FALSE(place_cursor(INT32_MIN, INT32_MIN, 31, 31, 640, 480).visible);
	EXPECT_FALSE(place_cursor(INT32_MAX, INT32_MAX, 0, 0, 640, 480).visible);
}

TEST(VbeAfCursor, ColorPacking)
{
	EXPECT_EQ(cursor_color(8, 15, 200, 100), 15u); // palette index
	EXPECT_EQ(cursor_color(15, 255, 255, 255), 0x7fffu);
	EXPECT_EQ(cursor_color(15, 255, 0, 0), 0x7c00u);
	EXPECT_EQ(cursor_color(16, 255, 255, 255), 0xffffu);
	EXPECT_EQ(cursor_color(16, 0, 255, 0), 0x07e0u);
	EXPECT_EQ(cursor_color(16, 0, 0, 255), 0x001fu);
	EXPECT_EQ(cursor_color(32, 0x12, 0x34, 0x56), 0x123456u);
}

TEST(VbeAfModeInfo, PixelFormats)
{
	const auto m8 = make_mode_info({0x101, 640, 480, 8, 640, HaveLinearBuffer});
	EXPECT_EQ(m8.XResolution, 640);
	EXPECT_EQ(m8.BitsPerPixel, 8);
	EXPECT_EQ(m8.LinBytesPerScanLine, 640);
	EXPECT_EQ(m8.MaxScanLineWidth, 640);
	EXPECT_EQ(m8.RedMaskSize, 0);

	const auto m16 = make_mode_info({0x111, 640, 480, 16, 1280, 0});
	EXPECT_EQ(m16.LinRedMaskSize, 5);
	EXPECT_EQ(m16.LinRedFieldPosition, 11);
	EXPECT_EQ(m16.LinGreenMaskSize, 6);

	const auto m32 = make_mode_info({0x112, 640, 480, 32, 2560, 0});
	EXPECT_EQ(m32.LinRedFieldPosition, 16);
	EXPECT_EQ(m32.LinRsvdMaskSize, 8);
	EXPECT_EQ(m32.BytesPerScanLine, 2560);
}

TEST(VbeAfModeInfo, BufferCounts)
{
	ModeDesc m = {0x101, 640, 480, 8, 640, HaveLinearBuffer | HaveMultiBuffer};
	m.max_buffers = 13;
	const auto info = make_mode_info(m);
	EXPECT_EQ(info.MaxBuffers, 13);
	EXPECT_EQ(info.BnkMaxBuffers, 13);
	EXPECT_EQ(info.LinMaxBuffers, 13);

	m.max_buffers = 300; // the per-model counts are 8-bit
	const auto many = make_mode_info(m);
	EXPECT_EQ(many.MaxBuffers, 300);
	EXPECT_EQ(many.LinMaxBuffers, 255);
}

// --- Drawing engine --------------------------------------------------------

// A surface with guard bytes before and after, to prove nothing outside it
// is touched.
class FillTest : public ::testing::Test {
protected:
	static constexpr size_t guard = 64;
	static constexpr uint8_t guard_value = 0xa5;

	void make(const uint16_t w, const uint16_t h, const uint8_t bpp)
	{
		pitch = static_cast<uint32_t>(w) * bpp;
		buffer.assign(guard + pitch * h + guard, guard_value);
		std::fill(buffer.begin() + guard, buffer.end() - guard, 0);
		surface                 = {};
		surface.mem             = buffer.data() + guard;
		surface.mem_size        = pitch * h;
		surface.pitch           = pitch;
		surface.width           = w;
		surface.height          = h;
		surface.bytes_per_pixel = bpp;
		clip                    = {0, 0, w - 1, h - 1};
	}

	uint32_t pixel(const int x, const int y) const
	{
		const auto* p = surface.mem + y * pitch + x * surface.bytes_per_pixel;
		uint32_t v    = 0;
		for (int i = surface.bytes_per_pixel - 1; i >= 0; --i) {
			v = (v << 8) | p[i];
		}
		return v;
	}

	void set_pixel(const int x, const int y, const uint32_t v)
	{
		auto* p = surface.mem + y * pitch + x * surface.bytes_per_pixel;
		for (int i = 0; i < surface.bytes_per_pixel; ++i) {
			p[i] = static_cast<uint8_t>(v >> (8 * i));
		}
	}

	// Every pixel gets a distinct non-zero value derived from its position.
	static uint32_t pattern_value(const int x, const int y, const uint8_t bpp)
	{
		const uint32_t v = static_cast<uint32_t>(y * 37 + x * 3 + 1) * 0x01010101u;
		return bpp == 4 ? v : (bpp == 2 ? (v & 0xffff) : (v & 0xff));
	}

	void fill_pattern()
	{
		for (int y = 0; y < surface.height; ++y) {
			for (int x = 0; x < surface.width; ++x) {
				set_pixel(x, y, pattern_value(x, y, surface.bytes_per_pixel));
			}
		}
	}

	std::vector<uint8_t> snapshot() const
	{
		return {surface.mem, surface.mem + surface.mem_size};
	}

	size_t count_nonzero() const
	{
		return static_cast<size_t>(std::count_if(
		        surface.mem, surface.mem + surface.mem_size,
		        [](uint8_t b) { return b != 0; }));
	}

	bool guards_intact() const
	{
		for (size_t i = 0; i < guard; ++i) {
			if (buffer[i] != guard_value ||
			    buffer[buffer.size() - 1 - i] != guard_value) {
				return false;
			}
		}
		return true;
	}

	std::vector<uint8_t> buffer = {};
	Surface surface             = {};
	ClipRect clip               = {};
	uint32_t pitch              = 0;
};

TEST_F(FillTest, Fill8bpp)
{
	make(16, 8, 1);
	EXPECT_EQ(fill_rect(surface, clip, 2, 1, 3, 2, 0x7f, Mix::Replace),
	          DrawResult::Drawn);
	EXPECT_EQ(pixel(2, 1), 0x7fu);
	EXPECT_EQ(pixel(4, 2), 0x7fu);
	EXPECT_EQ(pixel(5, 1), 0u);
	EXPECT_EQ(pixel(2, 3), 0u);
	EXPECT_EQ(count_nonzero(), 6u);
	EXPECT_TRUE(guards_intact());
}

TEST_F(FillTest, Fill16bpp)
{
	make(16, 8, 2);
	EXPECT_EQ(fill_rect(surface, clip, 0, 0, 2, 1, 0x12345678, Mix::Replace),
	          DrawResult::Drawn);
	EXPECT_EQ(pixel(0, 0), 0x5678u);
	EXPECT_EQ(pixel(1, 0), 0x5678u);
	EXPECT_EQ(pixel(2, 0), 0u);
	EXPECT_TRUE(guards_intact());
}

TEST_F(FillTest, Fill32bpp)
{
	make(16, 8, 4);
	EXPECT_EQ(fill_rect(surface, clip, 15, 7, 1, 1, 0xff102030, Mix::Replace),
	          DrawResult::Drawn);
	EXPECT_EQ(pixel(15, 7), 0xff102030u);
	EXPECT_EQ(count_nonzero(), 4u);
	EXPECT_TRUE(guards_intact());
}

TEST_F(FillTest, MixModes)
{
	make(4, 1, 1);
	fill_rect(surface, clip, 0, 0, 4, 1, 0xf0, Mix::Replace);
	fill_rect(surface, clip, 0, 0, 1, 1, 0x3c, Mix::Xor);
	fill_rect(surface, clip, 1, 0, 1, 1, 0x3c, Mix::And);
	fill_rect(surface, clip, 2, 0, 1, 1, 0x0f, Mix::Or);
	fill_rect(surface, clip, 3, 0, 1, 1, 0x00, Mix::Nop);
	EXPECT_EQ(pixel(0, 0), 0xccu);
	EXPECT_EQ(pixel(1, 0), 0x30u);
	EXPECT_EQ(pixel(2, 0), 0xffu);
	EXPECT_EQ(pixel(3, 0), 0xf0u);
	EXPECT_TRUE(is_valid_mix(4));
	EXPECT_FALSE(is_valid_mix(5));
}

TEST_F(FillTest, ClippedAtSurfaceEdges)
{
	make(8, 8, 2);
	EXPECT_EQ(fill_rect(surface, clip, -4, -4, 6, 6, 0xffff, Mix::Replace),
	          DrawResult::Clipped);
	EXPECT_EQ(count_nonzero(), 2u * 2u * 2u); // 2x2 pixels, 2 bytes each
	EXPECT_EQ(fill_rect(surface, clip, 6, 6, 100, 100, 0xffff, Mix::Replace),
	          DrawResult::Clipped);
	EXPECT_EQ(pixel(7, 7), 0xffffu);
	EXPECT_TRUE(guards_intact());
}

TEST_F(FillTest, ClippedToClipRect)
{
	make(8, 8, 1);
	clip = {2, 2, 3, 3}; // inclusive
	EXPECT_EQ(fill_rect(surface, clip, 0, 0, 8, 8, 1, Mix::Replace),
	          DrawResult::Clipped);
	EXPECT_EQ(count_nonzero(), 4u);
	EXPECT_EQ(pixel(2, 2), 1u);
	EXPECT_EQ(pixel(3, 3), 1u);
	EXPECT_EQ(pixel(4, 4), 0u);
}

TEST_F(FillTest, DegenerateAndOutsideAreEmpty)
{
	make(8, 8, 1);
	EXPECT_EQ(fill_rect(surface, clip, 0, 0, 0, 5, 1, Mix::Replace), DrawResult::Empty);
	EXPECT_EQ(fill_rect(surface, clip, 0, 0, 5, -1, 1, Mix::Replace), DrawResult::Empty);
	EXPECT_EQ(fill_rect(surface, clip, 8, 0, 5, 5, 1, Mix::Replace), DrawResult::Empty);
	EXPECT_EQ(fill_rect(surface, clip, -10, -10, 5, 5, 1, Mix::Replace),
	          DrawResult::Empty);
	clip = {5, 5, 4, 4}; // inverted clip rectangle
	EXPECT_EQ(fill_rect(surface, clip, 0, 0, 8, 8, 1, Mix::Replace), DrawResult::Empty);
	EXPECT_EQ(count_nonzero(), 0u);
	EXPECT_TRUE(guards_intact());
}

TEST_F(FillTest, ExtremeCoordinatesDoNotOverflow)
{
	make(8, 8, 4);
	EXPECT_EQ(fill_rect(surface, clip, INT32_MAX, INT32_MAX, INT32_MAX,
	                    INT32_MAX, 1, Mix::Replace),
	          DrawResult::Empty);
	// INT32_MIN + INT32_MAX - 1 == -2: ends left of / above the surface.
	EXPECT_EQ(fill_rect(surface, clip, INT32_MIN, INT32_MIN, INT32_MAX,
	                    INT32_MAX, 1, Mix::Replace),
	          DrawResult::Empty);
	EXPECT_EQ(count_nonzero(), 0u);
	// Starts far off-screen, ends far beyond: covers the whole surface.
	EXPECT_EQ(fill_rect(surface, clip, -1000000, -1000000, INT32_MAX,
	                    INT32_MAX, 1, Mix::Replace),
	          DrawResult::Clipped);
	EXPECT_EQ(count_nonzero(), 8u * 8u); // every pixel got low byte 1
	EXPECT_TRUE(guards_intact());
}

TEST_F(FillTest, ClipRectLargerThanMemoryIsRejected)
{
	// A surface whose nominal size exceeds the memory behind it must not
	// be written past its end.
	make(8, 8, 1);
	surface.mem_size = 8 * 4; // only four lines of memory
	EXPECT_EQ(fill_rect(surface, clip, 0, 0, 8, 8, 1, Mix::Replace),
	          DrawResult::Rejected);
	EXPECT_EQ(count_nonzero(), 0u);
	EXPECT_TRUE(guards_intact());
}

TEST_F(FillTest, InvalidSurfaceIsRejected)
{
	make(8, 8, 1);
	surface.bytes_per_pixel = 3;
	EXPECT_EQ(fill_rect(surface, clip, 0, 0, 1, 1, 1, Mix::Replace),
	          DrawResult::Rejected);
	surface.bytes_per_pixel = 1;
	surface.mem             = nullptr;
	EXPECT_EQ(fill_rect(surface, clip, 0, 0, 1, 1, 1, Mix::Replace),
	          DrawResult::Rejected);
}

// --- Scans -----------------------------------------------------------------

TEST_F(FillTest, ScanEndIsExclusive)
{
	make(16, 4, 1);
	EXPECT_EQ(draw_scan(surface, clip, 1, 2, 5, 9, Mix::Replace), DrawResult::Drawn);
	EXPECT_EQ(pixel(1, 1), 0u);
	EXPECT_EQ(pixel(2, 1), 9u);
	EXPECT_EQ(pixel(4, 1), 9u);
	EXPECT_EQ(pixel(5, 1), 0u);
	EXPECT_EQ(count_nonzero(), 3u);
	// Swapped ends draw the same span.
	EXPECT_EQ(draw_scan(surface, clip, 2, 5, 2, 9, Mix::Replace), DrawResult::Drawn);
	EXPECT_EQ(count_nonzero(), 6u);
	EXPECT_TRUE(guards_intact());
}

TEST_F(FillTest, ScanDegenerateAndClipped)
{
	make(16, 4, 2);
	EXPECT_EQ(draw_scan(surface, clip, 0, 3, 3, 1, Mix::Replace), DrawResult::Empty);
	EXPECT_EQ(draw_scan(surface, clip, 4, 0, 16, 1, Mix::Replace), DrawResult::Empty);
	EXPECT_EQ(draw_scan(surface, clip, -1, 0, 16, 1, Mix::Replace), DrawResult::Empty);
	EXPECT_EQ(count_nonzero(), 0u);
	EXPECT_EQ(draw_scan(surface, clip, 3, INT32_MIN, INT32_MAX, 0xffff, Mix::Replace),
	          DrawResult::Clipped);
	EXPECT_EQ(count_nonzero(), 16u * 2u);
	EXPECT_EQ(draw_scan(surface, clip, 0, 14, 20, 0xffff, Mix::Xor),
	          DrawResult::Clipped);
	EXPECT_EQ(pixel(15, 0), 0xffffu);
	EXPECT_TRUE(guards_intact());
}

// --- Lines -----------------------------------------------------------------

constexpr int32_t fx(const int32_t v)
{
	return v * 0x10000;
}

TEST_F(FillTest, LineEndpointsIncludedInAllOctants)
{
	make(16, 16, 1);
	const int cx = 8, cy = 8;
	const int ends[][2] = {{13, 10}, {10, 13}, {6, 13}, {3, 10},
	                       {3, 6},   {6, 3},   {10, 3}, {13, 6}};
	for (const auto& e : ends) {
		std::fill(surface.mem, surface.mem + surface.mem_size, 0);
		EXPECT_EQ(draw_line(surface, clip, fx(cx), fx(cy), fx(e[0]), fx(e[1]),
		                    1, Mix::Replace),
		          DrawResult::Drawn);
		EXPECT_EQ(pixel(cx, cy), 1u);
		EXPECT_EQ(pixel(e[0], e[1]), 1u);
		const auto steps = std::max(std::abs(e[0] - cx), std::abs(e[1] - cy));
		EXPECT_EQ(count_nonzero(), static_cast<size_t>(steps + 1))
		        << "to " << e[0] << "," << e[1];
	}
	EXPECT_TRUE(guards_intact());
}

TEST_F(FillTest, LineStraightDiagonalAndPoint)
{
	make(8, 8, 4);
	EXPECT_EQ(draw_line(surface, clip, fx(1), fx(2), fx(6), fx(2), 0x11223344, Mix::Replace),
	          DrawResult::Drawn);
	EXPECT_EQ(pixel(1, 2), 0x11223344u);
	EXPECT_EQ(pixel(6, 2), 0x11223344u);
	EXPECT_EQ(draw_line(surface, clip, fx(0), fx(0), fx(7), fx(7), 1, Mix::Replace),
	          DrawResult::Drawn);
	for (int i = 0; i < 8; ++i) {
		EXPECT_EQ(pixel(i, i), 1u);
	}
	EXPECT_EQ(draw_line(surface, clip, fx(5), fx(0), fx(5), fx(0), 7, Mix::Replace),
	          DrawResult::Drawn);
	EXPECT_EQ(pixel(5, 0), 7u);
	EXPECT_TRUE(guards_intact());
}

TEST_F(FillTest, LineFixedPointRounding)
{
	make(8, 8, 1);
	// 1.5 rounds to 2, 1.49 rounds to 1.
	draw_line(surface, clip, 0x18000, 0x14000, 0x18000, 0x14000, 1, Mix::Replace);
	EXPECT_EQ(pixel(2, 1), 1u);
	EXPECT_EQ(count_nonzero(), 1u);
	// -0.5 rounds to 0.
	draw_line(surface, clip, -0x8000, 0x30000, -0x8000, 0x30000, 2, Mix::Replace);
	EXPECT_EQ(pixel(0, 3), 2u);
}

TEST_F(FillTest, LineClippedAndOutside)
{
	make(8, 8, 1);
	EXPECT_EQ(draw_line(surface, clip, fx(-4), fx(3), fx(20), fx(3), 1, Mix::Replace),
	          DrawResult::Clipped);
	EXPECT_EQ(count_nonzero(), 8u);
	EXPECT_EQ(draw_line(surface, clip, fx(-10), fx(-10), fx(-1), fx(-5), 1, Mix::Replace),
	          DrawResult::Empty);
	clip = {2, 2, 4, 4};
	EXPECT_EQ(draw_line(surface, clip, fx(0), fx(0), fx(7), fx(7), 5, Mix::Replace),
	          DrawResult::Clipped);
	EXPECT_EQ(pixel(1, 1), 0u);
	EXPECT_EQ(pixel(2, 2), 5u);
	EXPECT_EQ(pixel(4, 4), 5u);
	EXPECT_EQ(pixel(5, 5), 0u);
	EXPECT_TRUE(guards_intact());
}

TEST_F(FillTest, LineExtremeCoordinatesStayInside)
{
	make(8, 8, 2);
	EXPECT_EQ(draw_line(surface, clip, INT32_MIN, INT32_MIN, INT32_MAX, INT32_MAX,
	                    0xffff, Mix::Replace),
	          DrawResult::Clipped);
	// The truncated 16.16 step of the DDA drifts by up to a pixel over
	// 65536 steps: the visible part stays within one pixel of the diagonal.
	int drawn = 0;
	for (int y = 0; y < 8; ++y) {
		for (int x = 0; x < 8; ++x) {
			if (pixel(x, y) != 0) {
				EXPECT_LE(std::abs(x - y), 1) << x << "," << y;
				++drawn;
			}
		}
	}
	EXPECT_GE(drawn, 7);
	EXPECT_TRUE(guards_intact());
}

TEST_F(FillTest, LineMatchesStubDdaOnTies)
{
	// Slope 1/2: every second minor coordinate lies exactly halfway and is
	// rounded up (floor of value + 0.5), as the FreeBE/AF stub does.
	make(8, 4, 1);
	EXPECT_EQ(draw_line(surface, clip, fx(0), fx(0), fx(6), fx(3), 1, Mix::Replace),
	          DrawResult::Drawn);
	const int expect_y[7] = {0, 1, 1, 2, 2, 3, 3};
	for (int x = 0; x < 7; ++x) {
		EXPECT_EQ(pixel(x, expect_y[x]), 1u) << x;
	}
	EXPECT_EQ(count_nonzero(), 7u);
	// Drawn backwards, the halfway points round up as well: same pixels.
	make(8, 4, 1);
	draw_line(surface, clip, fx(6), fx(3), fx(0), fx(0), 1, Mix::Replace);
	const int back_y[7] = {0, 1, 1, 2, 2, 3, 3};
	for (int x = 0; x < 7; ++x) {
		EXPECT_EQ(pixel(x, back_y[x]), 1u) << x;
	}
}

TEST_F(FillTest, LineXorAndMemoryLimit)
{
	make(8, 8, 1);
	draw_line(surface, clip, fx(0), fx(0), fx(7), fx(0), 0x0f, Mix::Replace);
	draw_line(surface, clip, fx(0), fx(0), fx(3), fx(0), 0xff, Mix::Xor);
	EXPECT_EQ(pixel(0, 0), 0xf0u);
	EXPECT_EQ(pixel(4, 0), 0x0fu);
	surface.mem_size = 8 * 4;
	const auto before = snapshot();
	EXPECT_EQ(draw_line(surface, clip, fx(0), fx(6), fx(7), fx(6), 1, Mix::Replace),
	          DrawResult::Rejected);
	EXPECT_EQ(snapshot(), before);
	EXPECT_TRUE(guards_intact());
}

// --- Blits -----------------------------------------------------------------

TEST_F(FillTest, ClipBlitShiftsSource)
{
	make(16, 16, 1);
	BlitRect r = {};
	EXPECT_EQ(clip_blit(surface, clip, 1, 2, 4, 3, 5, 6, r), DrawResult::Drawn);
	EXPECT_EQ(r.src_x, 1);
	EXPECT_EQ(r.dst_y, 6);
	EXPECT_EQ(r.width, 4);
	clip = {7, 7, 15, 15};
	EXPECT_EQ(clip_blit(surface, clip, 1, 2, 4, 3, 5, 6, r), DrawResult::Clipped);
	EXPECT_EQ(r.src_x, 3);
	EXPECT_EQ(r.src_y, 3);
	EXPECT_EQ(r.dst_x, 7);
	EXPECT_EQ(r.dst_y, 7);
	EXPECT_EQ(r.width, 2);
	EXPECT_EQ(r.height, 2);
	EXPECT_EQ(clip_blit(surface, clip, 0, 0, 4, 4, 0, 0, r), DrawResult::Empty);
	EXPECT_EQ(clip_blit(surface, clip, 0, 0, 0, 4, 8, 8, r), DrawResult::Empty);
}

TEST_F(FillTest, BlitCopiesAtAllDepths)
{
	for (const uint8_t bpp : {1, 2, 4}) {
		make(16, 8, bpp);
		fill_pattern();
		EXPECT_EQ(blit_rect(surface, clip, 0, 0, 3, 2, 10, 5, Mix::Replace),
		          DrawResult::Drawn);
		for (int y = 0; y < 2; ++y) {
			for (int x = 0; x < 3; ++x) {
				EXPECT_EQ(pixel(10 + x, 5 + y), pattern_value(x, y, bpp));
			}
		}
		EXPECT_EQ(pixel(13, 5), pattern_value(13, 5, bpp));
		EXPECT_EQ(pixel(9, 5), pattern_value(9, 5, bpp));
		EXPECT_TRUE(guards_intact());
	}
}

TEST_F(FillTest, OverlappingBlitsMatchACopyInEveryDirection)
{
	const int moves[][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1},
	                        {2, 3}, {-3, -2}, {3, -1}, {-1, 2}};
	for (const uint8_t bpp : {1, 2, 4}) {
		for (const auto& m : moves) {
			make(12, 12, bpp);
			fill_pattern();
			// Expected: the original pixels of the source rectangle.
			const int sx = 3, sy = 3, w = 6, h = 5;
			std::vector<uint32_t> expected;
			for (int y = 0; y < h; ++y) {
				for (int x = 0; x < w; ++x) {
					expected.push_back(pixel(sx + x, sy + y));
				}
			}
			EXPECT_EQ(blit_rect(surface, clip, sx, sy, w, h, sx + m[0],
			                    sy + m[1], Mix::Replace),
			          DrawResult::Drawn);
			for (int y = 0; y < h; ++y) {
				for (int x = 0; x < w; ++x) {
					EXPECT_EQ(pixel(sx + m[0] + x, sy + m[1] + y),
					          expected[static_cast<size_t>(y * w + x)])
					        << "bpp " << int(bpp) << " move " << m[0]
					        << "," << m[1] << " at " << x << "," << y;
				}
			}
			EXPECT_TRUE(guards_intact());
		}
	}
}

TEST_F(FillTest, BlitMixes)
{
	make(8, 2, 1);
	set_pixel(0, 0, 0xf0);
	set_pixel(1, 0, 0xf0);
	set_pixel(2, 0, 0xf0);
	set_pixel(3, 0, 0xf0);
	for (int x = 0; x < 4; ++x) {
		set_pixel(x, 1, 0x3c);
	}
	blit_rect(surface, clip, 0, 1, 1, 1, 0, 0, Mix::Xor);
	blit_rect(surface, clip, 1, 1, 1, 1, 1, 0, Mix::And);
	blit_rect(surface, clip, 2, 1, 1, 1, 2, 0, Mix::Or);
	blit_rect(surface, clip, 3, 1, 1, 1, 3, 0, Mix::Nop);
	EXPECT_EQ(pixel(0, 0), 0xccu);
	EXPECT_EQ(pixel(1, 0), 0x30u);
	EXPECT_EQ(pixel(2, 0), 0xfcu);
	EXPECT_EQ(pixel(3, 0), 0xf0u);
}

TEST_F(FillTest, BlitClippedDestinationTakesMatchingSource)
{
	make(8, 8, 1);
	fill_pattern();
	const auto original = snapshot();
	clip = {3, 3, 4, 4};
	EXPECT_EQ(blit_rect(surface, clip, 0, 0, 8, 8, 1, 1, Mix::Replace),
	          DrawResult::Clipped);
	EXPECT_EQ(pixel(3, 3), pattern_value(2, 2, 1));
	EXPECT_EQ(pixel(4, 4), pattern_value(3, 3, 1));
	EXPECT_EQ(pixel(5, 5), original[5 * 8 + 5]);
	EXPECT_EQ(pixel(2, 2), original[2 * 8 + 2]);
}

TEST_F(FillTest, BlitSourceOutsideSurfaceIsRejected)
{
	make(8, 8, 2);
	fill_pattern();
	const auto before = snapshot();
	EXPECT_EQ(blit_rect(surface, clip, 6, 6, 4, 4, 0, 0, Mix::Replace),
	          DrawResult::Rejected);
	EXPECT_EQ(blit_rect(surface, clip, -1, 0, 2, 2, 4, 4, Mix::Replace),
	          DrawResult::Rejected);
	EXPECT_EQ(blit_rect(surface, clip, INT32_MAX, INT32_MAX, 2, 2, 0, 0, Mix::Replace),
	          DrawResult::Rejected);
	// The destination clip shifts the source far outside.
	EXPECT_EQ(blit_rect(surface, clip, 0, 0, INT32_MAX, INT32_MAX, -1000000,
	                    -1000000, Mix::Replace),
	          DrawResult::Rejected);
	EXPECT_EQ(blit_rect(surface, clip, 0, 0, 4, 4, INT32_MAX, INT32_MAX, Mix::Replace),
	          DrawResult::Empty);
	EXPECT_EQ(snapshot(), before);
	EXPECT_TRUE(guards_intact());
}

TEST_F(FillTest, BlitRespectsMemoryLimit)
{
	make(8, 8, 1);
	fill_pattern();
	surface.mem_size = 8 * 4; // only four lines of memory
	const auto before = snapshot();
	EXPECT_EQ(blit_rect(surface, clip, 0, 0, 2, 2, 0, 6, Mix::Replace),
	          DrawResult::Rejected);
	EXPECT_EQ(blit_rect(surface, clip, 0, 6, 2, 2, 0, 0, Mix::Replace),
	          DrawResult::Rejected);
	EXPECT_EQ(snapshot(), before);
	EXPECT_TRUE(guards_intact());
}

TEST_F(FillTest, PutImage)
{
	make(8, 8, 2);
	const std::vector<uint8_t> image = {0x34, 0x12, 0x78, 0x56, 0, 0, // pitch 6
	                                    0xcd, 0xab, 0x01, 0xef, 0, 0};
	BlitRect r = {0, 0, 5, 6, 2, 2};
	EXPECT_EQ(put_image(surface, image.data(), 6, r, Mix::Replace), DrawResult::Drawn);
	EXPECT_EQ(pixel(5, 6), 0x1234u);
	EXPECT_EQ(pixel(6, 6), 0x5678u);
	EXPECT_EQ(pixel(5, 7), 0xabcdu);
	EXPECT_EQ(pixel(6, 7), 0xef01u);
	EXPECT_EQ(put_image(surface, image.data(), 6, r, Mix::Xor), DrawResult::Drawn);
	EXPECT_EQ(count_nonzero(), 0u);

	const auto before = snapshot();
	EXPECT_EQ(put_image(surface, image.data(), 3, r, Mix::Replace),
	          DrawResult::Rejected); // pitch shorter than a row
	r.dst_x = 7;
	EXPECT_EQ(put_image(surface, image.data(), 6, r, Mix::Replace),
	          DrawResult::Rejected); // not inside the surface
	r.dst_x = -1;
	EXPECT_EQ(put_image(surface, image.data(), 6, r, Mix::Replace),
	          DrawResult::Rejected);
	EXPECT_EQ(put_image(surface, nullptr, 6, r, Mix::Replace), DrawResult::Rejected);
	EXPECT_EQ(snapshot(), before);
	EXPECT_TRUE(guards_intact());
}

// --- Transparent blits -----------------------------------------------------

TEST_F(FillTest, TransparentBlitSkipsKeyAtAllDepths)
{
	for (const uint8_t bpp : {1, 2, 4}) {
		make(8, 4, bpp);
		const uint32_t key   = 0x11223344u & (bpp == 4 ? 0xffffffffu : (bpp == 2 ? 0xffffu : 0xffu));
		const uint32_t other = 0x55667788u & (bpp == 4 ? 0xffffffffu : (bpp == 2 ? 0xffffu : 0xffu));
		set_pixel(0, 0, key);
		set_pixel(1, 0, other);
		set_pixel(2, 0, key);
		set_pixel(3, 0, other);
		for (int x = 0; x < 4; ++x) {
			set_pixel(x, 2, 0x99999999u);
		}
		// The key has bits above the depth set: they must be ignored.
		EXPECT_EQ(blit_rect(surface, clip, 0, 0, 4, 1, 0, 2, Mix::Replace,
		                    key | (bpp == 4 ? 0 : 0xab000000u)),
		          DrawResult::Drawn);
		const uint32_t keep = 0x99999999u & (bpp == 4 ? 0xffffffffu : (bpp == 2 ? 0xffffu : 0xffu));
		EXPECT_EQ(pixel(0, 2), keep) << "bpp " << int(bpp);
		EXPECT_EQ(pixel(1, 2), other) << "bpp " << int(bpp);
		EXPECT_EQ(pixel(2, 2), keep) << "bpp " << int(bpp);
		EXPECT_EQ(pixel(3, 2), other) << "bpp " << int(bpp);
		EXPECT_TRUE(guards_intact());
	}
}

TEST_F(FillTest, TransparentBlitOverlapsAndClips)
{
	make(12, 12, 1);
	fill_pattern();
	// Make every second source pixel transparent.
	for (int y = 3; y < 8; ++y) {
		for (int x = 3; x < 9; x += 2) {
			set_pixel(x, y, 0);
		}
	}
	const auto before = snapshot();
	auto at = [&](int x, int y) { return before[static_cast<size_t>(y * 12 + x)]; };
	EXPECT_EQ(blit_rect(surface, clip, 3, 3, 6, 5, 4, 4, Mix::Replace, 0u),
	          DrawResult::Drawn);
	for (int y = 0; y < 5; ++y) {
		for (int x = 0; x < 6; ++x) {
			const auto src = at(3 + x, 3 + y);
			const auto old = at(4 + x, 4 + y);
			EXPECT_EQ(pixel(4 + x, 4 + y), src == 0 ? old : src)
			        << x << "," << y;
		}
	}
	clip = {5, 5, 5, 5};
	EXPECT_EQ(blit_rect(surface, clip, 0, 0, 12, 12, 0, 0, Mix::Xor, 0u),
	          DrawResult::Clipped);
	EXPECT_TRUE(guards_intact());
}

// --- Mono images -----------------------------------------------------------

TEST_F(FillTest, MonoImageBitOrderAndColors)
{
	make(18, 2, 2);
	const uint8_t bits[] = {0xa0, 0x01}; // 1010 0000 0000 0001
	const BlitRect r     = {0, 0, 1, 0, 16, 1};
	EXPECT_EQ(put_mono_image(surface, bits, 2, 0, r, 0x1111, Mix::Replace,
	                         0x2222, Mix::Replace),
	          DrawResult::Drawn);
	EXPECT_EQ(pixel(1, 0), 0x1111u);
	EXPECT_EQ(pixel(2, 0), 0x2222u);
	EXPECT_EQ(pixel(3, 0), 0x1111u);
	EXPECT_EQ(pixel(4, 0), 0x2222u);
	EXPECT_EQ(pixel(15, 0), 0x2222u);
	EXPECT_EQ(pixel(0, 0), 0u); // destination starts at x = 1
	EXPECT_TRUE(guards_intact());
}

TEST_F(FillTest, MonoImageTransparentBackgroundAndMixes)
{
	make(8, 2, 1);
	fill_rect(surface, clip, 0, 0, 8, 2, 0x0f, Mix::Replace);
	const uint8_t bits[] = {0xc3}; // 1100 0011
	const BlitRect r     = {0, 0, 0, 0, 8, 1};
	EXPECT_EQ(put_mono_image(surface, bits, 1, 0, r, 0xf0, Mix::Replace, 0x00,
	                         Mix::Nop),
	          DrawResult::Drawn);
	EXPECT_EQ(pixel(0, 0), 0xf0u);
	EXPECT_EQ(pixel(2, 0), 0x0fu); // background untouched
	EXPECT_EQ(pixel(7, 0), 0xf0u);
	const BlitRect r2 = {0, 0, 0, 1, 8, 1};
	put_mono_image(surface, bits, 1, 0, r2, 0xff, Mix::Xor, 0xff, Mix::And);
	EXPECT_EQ(pixel(0, 1), 0xf0u); // 0x0f ^ 0xff
	EXPECT_EQ(pixel(2, 1), 0x0fu); // 0x0f & 0xff
}

TEST_F(FillTest, MonoImageBitOffsetAndPitch)
{
	make(8, 3, 1);
	// Two rows, pitch 2; draw bits 5..10 of each row.
	const uint8_t bits[] = {0x04, 0x20, // 0000 0100 0010 0000
	                        0x02, 0x00};
	const BlitRect r     = {0, 0, 1, 1, 6, 2};
	EXPECT_EQ(put_mono_image(surface, bits, 2, 5, r, 7, Mix::Replace, 0, Mix::Nop),
	          DrawResult::Drawn);
	EXPECT_EQ(pixel(1, 1), 7u); // bit 5 of row 0
	EXPECT_EQ(pixel(6, 1), 7u); // bit 10 of row 0
	EXPECT_EQ(pixel(2, 2), 7u); // bit 6 of row 1
	EXPECT_EQ(count_nonzero(), 3u);
}

TEST_F(FillTest, MonoImageRejectsBadLayoutAndDestination)
{
	make(8, 4, 4);
	const uint8_t bits[] = {0xff, 0xff};
	const auto before    = snapshot();
	BlitRect r           = {0, 0, 0, 0, 9, 1};
	EXPECT_EQ(put_mono_image(surface, bits, 1, 0, r, 1, Mix::Replace, 2, Mix::Replace),
	          DrawResult::Rejected); // 9 bits in a 1-byte row
	r = {0, 0, 0, 0, 4, 1};
	EXPECT_EQ(put_mono_image(surface, bits, 1, 5, r, 1, Mix::Replace, 2, Mix::Replace),
	          DrawResult::Rejected); // bits 5..8 do not fit either
	r = {0, 0, 6, 0, 4, 1};
	EXPECT_EQ(put_mono_image(surface, bits, 2, 0, r, 1, Mix::Replace, 2, Mix::Replace),
	          DrawResult::Rejected); // destination past the right edge
	EXPECT_EQ(put_mono_image(surface, nullptr, 2, 0, r, 1, Mix::Replace, 2, Mix::Replace),
	          DrawResult::Rejected);
	r = {0, 0, 0, 0, 0, 1};
	EXPECT_EQ(put_mono_image(surface, bits, 2, 0, r, 1, Mix::Replace, 2, Mix::Replace),
	          DrawResult::Empty);
	EXPECT_EQ(snapshot(), before);
	EXPECT_TRUE(guards_intact());
}

} // namespace
