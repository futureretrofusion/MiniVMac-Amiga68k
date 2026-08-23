# Source provenance

| Item | Value |
|---|---|
| Upstream project | Mini vMac |
| Upstream version | 36.04 |
| Upstream repository | https://github.com/ryandesign/minivmac |
| Pinned revision | `cee5685e76d3953cfdfcc83b937b13d7de2383f8` |
| Derivative | Future Retro Fusion AmigaOS 68k port |
| Release | V0.5.20 |
| Verified emulator core | V0.5.19 |

## Corresponding-source layout

- `source/MacPlus/` — patched source corresponding to the Mac Plus core build
- `source/MacII16/` — patched source corresponding to the 16-colour Mac II core build
- `source/MacII256/` — patched source corresponding to the 256-colour Mac II core build
- `build/` — exact V0.5.19 core patch/build/audit scripts retained by V0.5.20
- `shared-hfs-bridge/` — V0.5.20 MiniVMacShared bridge source/build controls and retained dependency notices
- `tools/` — publisher/toolchain recovery/provenance helpers
- `release/` — hashes and build environment record

The three emulator source snapshots correspond to the verified V0.5.19 core.
V0.5.20 layers the shared-HFS bridge around that unchanged core.
