# Building V0.5.20

## Emulator core

V0.5.20 deliberately retains the verified V0.5.19 emulator core. The three
corresponding patched source snapshots are in `source/`.

Verified core cross toolchain:

```text
m68k-amigaos-gcc (GCC) 6.5.0b 20260807212032
GNU assembler (GNU Binutils) 2.39.0.241223-114644
Assembler source:
  https://github.com/AmigaPorts/binutils-gdb
  472f16ba0ad9ed551a92dd8a7c6b8fbe9bc98a4e
```

The Binutils 2.39 assembler is intentional. A newer Binutils 2.46 assembler
was observed to reject valid generated m68k code with `invalid byte branch
offset`. The 2.39 assembler was verified against the exact previously failing
Mini vMac assembly.

The V0.5.19 core build/patch/audit scripts are retained in `build/`.

## V0.5.20 shared-HFS bridge

The complete staged bridge package is under `shared-hfs-bridge/`. Its own
build script and any vendored third-party source/license notices are retained
there. Generated executables, HFS images and user data are not part of the Git
tree.

The expected runtime interface is:

```text
MiniVMacShared --emulator <Mini vMac executable> --shared <AmigaDOS drawer> --shared-name AMIGA -- [Mini vMac options]
```

## External dependencies

The Amiga cross compiler, AmigaOS NDK/header environment, AHI development
headers and RTG/P96/CyberGraphX development interfaces are not bundled here.
They must be installed separately under their respective licenses.

No ROM or guest operating-system image is needed to compile the emulator.
