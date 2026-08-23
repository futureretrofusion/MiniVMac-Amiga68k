# Mini vMac AmigaOS 68k V0.5.20 — Shared HFS Folder Bridge

V0.5.20 adds the requested local-directory-as-hard-drive feature without
changing the verified V0.5.19 emulator core.

The Macintosh sees a normal HFS volume. The selected Amiga drawer is packed
into an HFS image before launch and transactionally synchronized back after a
clean Mini vMac exit.

```text
Amiga drawer
    ↓
<drawer>.minivmac.hfv
    ↓
Mini vMac disk image
    ↓
Finder volume "AMIGA"
    ↓ clean quit
transactional export
    ↓
Amiga drawer
```

## Build on Linux host

```bash
cd ~/Downloads
unzip -o Mini_vMac_Amiga68k_V0_5_20_Shared_HFS_Folder_Bridge.zip
cd Mini_vMac_Amiga68k_V0_5_20_Shared_HFS_Folder_Bridge

chmod +x build_v0520_shared_hfs.sh
./build_v0520_shared_hfs.sh
```

Expected output:

```text
~/Documents/Amiga/MiniVMacShared_V0_5_20/bin/MiniVMacShared
```

## Use on Amiga

Put `MiniVMacShared` beside the proven V0.5.19 emulator and create a test
drawer such as `Work:MiniVMac/Shared`.

```text
MiniVMacShared \
  --emulator PROGDIR:MiniVMacII256Amiga68k.V0_5_19_060FPU_RTGFullscreen_MouseGrab_PauseGate_GAS239 \
  --shared Work:MiniVMac/Shared \
  --shared-name AMIGA \
  -- \
  --screenmode
```

Options:

```text
--emulator PATH
--shared DRAWER
--shared-name NAME
--shared-size MB       16..1024; default 128
--recover
--force-unlock
--                    remaining arguments go to Mini vMac
```

## Data safety

The host drawer is fingerprinted before launch. On clean exit, the whole HFS
volume is first exported to a new sibling drawer. The original is replaced only
when its fingerprint is unchanged.

On an abnormal Mini vMac exit, the original drawer is not synchronized over.
The `.minivmac.hfv` image and `.minivmac.lock` remain for recovery.

```text
MiniVMacShared --shared Work:MiniVMac/Shared --recover
```

Recovery writes to a separate `Shared.recovered-<timestamp>` drawer.

## Macintosh metadata

Data forks are normal Amiga files. Resource forks and Finder metadata are kept
under `.minivmac_meta/` so they can survive the AmigaDOS round trip.

## Release status

Do not publish V0.5.20 to GitHub yet. First prove the helper builds and passes
the Amiga runtime test in `AMIGA_TEST_PLAN.md`. V0.5.19 remains the protected
fallback.
