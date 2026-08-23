# Mini vMac for AmigaOS 68k

Native AmigaOS 68k port work based on **Mini vMac 36.04**.

Upstream project: https://github.com/ryandesign/minivmac  
Pinned upstream revision: `cee5685e76d3953cfdfcc83b937b13d7de2383f8`

This repository contains the complete corresponding source for the verified
**V0.5.19** AmigaOS 68k emulator core plus the **V0.5.20**
MiniVMacShared bridge:

- Macintosh Plus core
- Macintosh II, 16-colour core
- Macintosh II, 256-colour core
- MiniVMacShared synchronized HFS folder bridge

## AmigaOS port features

- native AmigaOS 68k build
- RTG windowed/fullscreen output
- ASL ScreenMode selection
- native planar/PAL path retained
- keyboard and mouse
- mouse grab/release
- AHI audio
- numbered raw disk-image handling
- multiple-instance support
- hard host pause gate
- 68060 + 68881 optimized build profile
- V0.5.20 MiniVMacShared synchronized AmigaDOS-folder ↔ writable HFS bridge
- crash recovery and host-change protection for shared-folder synchronization

## Shared Amiga folder (V0.5.20)

Launch the verified Mini vMac core through `MiniVMacShared` and pass `--shared <AmigaDOS drawer>` plus an optional `--shared-name`. The bridge presents a normal writable HFS disk to the Macintosh and synchronizes back on clean exit. Runtime `.hfv` files are deliberately not stored in this repository.

## License

Mini vMac upstream source files state **GNU GPL version 2**. The AmigaOS
derivative and its modifications are distributed under **GPL-2.0-only**.

See [COPYING](COPYING), [NOTICE.md](NOTICE.md), and
[SOURCE_PROVENANCE.md](SOURCE_PROVENANCE.md).

## ROMs and operating-system media

**No Macintosh ROM, Mac OS disk image, Amiga Kickstart ROM, or other
copyrighted operating-system image is included.**

Users must provide any required ROM and guest operating-system media
themselves and must have the right to use them.

## Build

See [BUILDING.md](BUILDING.md).

The verified V0.5.20 build uses:

- `m68k-amigaos-gcc (GCC) 6.5.0b 20260807212032`
- `GNU assembler (GNU Binutils) 2.39.0.241223-114644`
- AmigaPorts/binutils-gdb commit `472f16ba0ad9ed551a92dd8a7c6b8fbe9bc98a4e`

The repository contains source; verified executables are published as
GitHub Release assets alongside an exact source archive.
