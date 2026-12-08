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
	info.MaxBuffers          = 1;
	info.MaxBytesPerScanLine = static_cast<uint16_t>(mode.pitch);
	info.MaxScanLineWidth    = mode.width;
	info.LinBytesPerScanLine = static_cast<uint16_t>(mode.pitch);
	info.BnkMaxBuffers       = 1;
	info.LinMaxBuffers       = 1;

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
	put_le32(image, offsetof(DriverHeader, LinearSize), params.total_memory_kb);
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

// Functions with a non-null pointer after InitDriver (M1).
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
        Fn::DrawRect,
};

struct State {
	bool enabled = false;
	bool trace   = false;
	bool strict  = true;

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
};

State state = {};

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

Surface current_surface()
{
	Surface s = {};
	if (!state.mode) {
		return s;
	}
	s.mem             = vga.mem.linear;
	s.mem_size        = vga.vmemsize;
	s.pitch           = state.mode->pitch;
	s.width           = state.mode->width;
	s.height          = state.mode->height;
	s.bytes_per_pixel = static_cast<uint8_t>(state.mode->bits_per_pixel / 8);
	return s;
}

void write_dc32(const uint32_t offset, const uint32_t value)
{
	mem_writed(state.dc_linear + offset, value);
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
	if (buffers > 1) {
		return fail("multiple buffers not supported");
	}
	if ((raw & ModeFlagVirtualScroll) &&
	    (virtual_x > mode->width || virtual_y > mode->height)) {
		return fail("virtual screen larger than the mode");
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

	state.mode     = mode;
	state.clip     = {0, 0, mode->width - 1, mode->height - 1};
	state.fore_mix = Mix::Replace;

	if (bpl_ptr) {
		mem_writed(bpl_out, mode->pitch);
	}
	write_dc32(offsetof(DriverHeader, BufferEndX), mode->width - 1u);
	write_dc32(offsetof(DriverHeader, BufferEndY), mode->height - 1u);
	write_dc32(offsetof(DriverHeader, OriginOffset), 0);
	write_dc32(offsetof(DriverHeader, OffscreenOffset), mode->pitch * mode->height);
	write_dc32(offsetof(DriverHeader, OffscreenStartY), mode->height);
	write_dc32(offsetof(DriverHeader, OffscreenEndY), mode->height - 1u);

	trace(index, "(mode=%04x, v=%dx%d, buffers=%d) -> 0, pitch=%u",
	      raw, virtual_x, virtual_y, buffers, mode->pitch);
	reg_eax = 0;
}

void restore_text_mode()
{
	INT10_SetVideoMode(0x03);
	state.mode = nullptr;
	trace(static_cast<uint32_t>(Fn::RestoreTextMode), "()");
}

void set_display_start(const CallArgs& args)
{
	const auto x = args.s32(1);
	const auto y = args.s32(2);
	// The VESA routine's retrace wait runs real-mode code, which is not
	// possible from inside this protected-mode call, so waitVRT is ignored.
	if (state.mode && x >= 0 && y >= 0 && x <= 0xffff && y <= 0xffff) {
		VESA_SetDisplayStart(static_cast<uint16_t>(x),
		                     static_cast<uint16_t>(y),
		                     false);
	}
	trace(static_cast<uint32_t>(Fn::SetDisplayStart), "(x=%d, y=%d)", x, y);
}

void set_buffer(const Fn fn, const CallArgs& args)
{
	const auto buffer = args.s32(1);
	if (buffer != 0) {
		reject(static_cast<uint32_t>(fn), "only buffer 0 exists");
	}
	trace(static_cast<uint32_t>(fn), "(index=%d)", buffer);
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
	if (!is_valid_mix(fore)) {
		reject(index, "unsupported foreground mix");
	} else {
		state.fore_mix = static_cast<Mix>(fore);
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
	case Fn::SetActiveBuffer:
	case Fn::SetVisibleBuffer: set_buffer(fn, args); break;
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
	case Fn::DrawRect: draw_rect(args); break;
	default:
		// Not relocated by InitDriver, so a well-behaved client never
		// gets here.
		reject(index, "function not implemented");
		reg_eax = static_cast<uint32_t>(-1);
		break;
	}
	return CBRET_NONE;
}

std::vector<ModeDesc> collect_modes(const bool accel2d)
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
		if (m.pitch * m.height > vga.vmemsize) {
			continue;
		}
		m.attributes = HaveBankedBuffer | HaveLinearBuffer |
		               (accel2d ? HaveAccel2D : 0);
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
	state.strict  = conf->Get_bool("strict_validation");
	state.modes   = collect_modes(conf->Get_bool("accel2d"));
	if (state.modes.empty()) {
		LOG_WARNING("VBEAF: No usable video modes; VBE/AF disabled");
		state.enabled = false;
		return;
	}

	state.callback = CALLBACK_Allocate();
	CALLBACK_Setup(state.callback, &vbeaf_callback, CB_RETN, "VBE/AF driver");

	ImageParams params      = {};
	params.modes            = state.modes;
	params.total_memory_kb  = vga.vmemsize / 1024;
	params.linear_base      = PciGfxLfbBase;
	params.callback_number  = state.callback;
	const auto image        = build_driver_image(params, &state.layout);

	VFILE_Register("VBEAF.DRV", image);
	AUTOEXEC_SetVariable("VBEAF_PATH", "Z:\\");

	LOG_MSG("VBEAF: BaseBox VBE/AF %x.%02x driver on Z:\\VBEAF.DRV, %zu modes, "
	        "%zu functions%s%s",
	        Version >> 8,
	        Version & 0xff,
	        state.modes.size(),
	        implemented_functions.size(),
	        conf->Get_bool("accel2d") ? "" : ", acceleration masked",
	        state.trace ? ", tracing" : "");
}
