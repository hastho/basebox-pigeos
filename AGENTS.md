# AGENTS.md - DOSBox Staging

## Build Commands

```shell
# Setup and build (Meson only - ignore CMakeLists.txt)
meson setup build
meson compile -C build

# Debug build
meson setup -Dbuildtype=debug build/debug

# Debugger build
meson setup -Denable_debugger=normal build/debugger

# Sanitizer build (address,undefined)
meson setup -Dbuildtype=debug --native-file=.github/meson/native-clang.ini \
  -Doptimization=0 -Db_sanitize=address,undefined build/sanitizer
```

## Testing

```shell
# Run all tests (debug build required)
meson test -C build/debug

# Run single test
./build/debug/tests/<TEST_NAME> --gtest_filter=<TEST_CASE_NAME>

# List tests
meson test -C build/debug --list | grep gtest
```

**Note**: Tests are disabled in release builds by default.

## Code Quality

```shell
# Format changed files (requires clang-format >= 15.0.0)
./scripts/format-commit.sh

# Verify formatting
./scripts/format-commit.sh --verify

# Linting
./scripts/verify-bash.sh       # Shell scripts
./scripts/verify-python.sh     # Python (pylint)
./scripts/verify-markdown.sh   # Markdown (mdl)
```

## Important Quirks

- **Ignore CMakeLists.txt** - CMake support is experimental/internal only
- **GCC `-Os` bug** - Release builds with `CXXFLAGS="-Os"` hang; use `minsize` buildtype instead
- **ccache recommended** - Set `CCACHE_SLOPPINESS="pch_defines,time_macros"` for precompiled headers
- **Tracy profiler** - Enable with `-Dtracy=true`
- **Include order** - Use `scripts/verify-ctype-algorithm-include-order.sh` to check

## Architecture

- Main entrypoints: `src/main.cpp`, `src/dosbox.cpp`
- Internal libs in `src/` subdirs (cpu, dos, fpu, gui, hardware, etc.)
- Third-party in `src/libs/` (loguru, decoders, nuked, etc.)
- Subprojects in `subprojects/` (SDL2, fluidsynth, etc.)

## Dependency Management Strategy

BaseBox uses Meson wraps for maximum platform compatibility (Raspberry Pi, Debian, Fedora, macOS without Homebrew).

### Wrap Status
- **zlib**: System-only (zlib-ng requires CMake, disabled)
- **libpng**: Wrap available (`fallback: ['libpng', 'png_dep']`)
- **opusfile**: System-only (uses autotools, no Meson build)
- **SDL2**: Wrap available
- **SDL2_net**: System-only (wrap doesn't properly provide dependency)
- **speexdsp**: Wrap available (`fallback: ['speexdsp', 'speexdsp_dep']`)
- **slirp**: Wrap available (`fallback: ['slirp', 'libslirp_dep']`)
- **fluidsynth**: Wrap available (`fallback: ['fluidsynth', 'fluidsynth_dep']`)
- **mt32emu**: Wrap available (`fallback: ['mt32emu', 'mt32emu_dep']`)
- **tracy**: Wrap available (`fallback: ['tracy', 'tracy_dep']`)

### Build Flags for PC-GEOS

```shell
# macOS: Force wraps to avoid Homebrew dependency hell
meson setup build --wrap-mode=forcefallback \
  -Duse_fluidsynth=false \
  -Duse_mt32emu=false

# Linux: Default wrap mode (system packages preferred)
meson setup build -Duse_fluidsynth=false -Duse_mt32emu=false
```

### Implementation Status
- [x] Simplify zlib to system-only
- [x] Add fallback support to all dependencies in meson.build
- [x] Fix src/libs/zmbv/meson.build (remove system_zlib_ng_dep reference)
- [x] Test meson setup with --wrap-mode=forcefallback (local: 1667 targets)
- [x] Compile and verify build works
- [x] Commit changes to Git (v0.82.0-pigeos.76)
- [x] Tag v0.82.0-pigeos.76 (meson wraps + reverted GH actions)
- [x] Fix actions/cache@v4 on main (was v3.3.2 deprecated)
- [x] All GH actions pass on main with v76 tag
- [x] ~~Port --wrap-mode=forcefallback to macos.yml~~ (CANCELED: Python 3.14/3.13 + glib 2.78.0 distutils issue)
- [x] ~~Simplify macos.yml (remove Homebrew install steps)~~ (CANCELED)
- [x] ~~Remove dylibbundler dependency in macOS workflow~~ (CANCELED)
- [x] Update actions/checkout@v4 to Node.js 24 version (actions/checkout@v6)
- [x] Modify linux.yml to provide proper APT packages for Raspberry Pi
- [x] Create raspberry-pi-apt.txt packages file
- [x] Create raspberry-pi.yml workflow (self-hosted, ARM64)
- [x] Research best runner for Raspberry Pi: Local Pi 4 recommended
- [ ] Setup self-hosted runner on local Pi 4
- [ ] Test raspberry-pi.yml workflow on Pi 4
- [x] Add Debian packaging for pcgeos-basebox (control, rules, copyright, lintian)
- [x] Update scripts/build-debian-package.sh (DEBIAN_VERSION=12, debhelper 13, fork URLs)
- [x] Create packages/debian-12-development.txt (without fluidsynth/mt32emu)
- [x] Update .github/workflows/debian-package.yml for pcgeos-basebox
- [x] Fix .gitignore /debian/ to not shadow contrib/linux/debian/
- [x] Test debian-package CI on hastho repo (success, artifact uploaded)
- [x] Tag v0.82.0-pigeos.78 (Debian packaging)

## PC-GEOS Feature Configuration

Features disabled for PC-GEOS (retro computing focus):
- **FluidSynth**: Disabled (`-Duse_fluidsynth=false`) - modern MIDI synthesis not needed
- **MT32Emu**: Disabled (`-Duse_mt32emu=false`) - MT-32 emulation not needed

Features kept enabled:
- **SDL_net**: Enabled for networking capabilities
- **slirp**: Enabled for virtual networking
- **SpeexDSP**: Enabled for audio processing