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

} // namespace
