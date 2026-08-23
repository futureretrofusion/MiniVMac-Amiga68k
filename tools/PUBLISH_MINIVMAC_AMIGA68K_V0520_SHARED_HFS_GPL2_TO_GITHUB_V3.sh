#!/usr/bin/env bash
# Mini vMac AmigaOS 68k V0.5.20 — GPLv2 GitHub Publisher V3
# Generated 2026-08-24
#
# Publishes a GPLv2-compliant source repository and V0.5.20 release.
# V0.5.20 retains the verified V0.5.19 emulator core and adds MiniVMacShared.
#
# Repository:
#   futureretrofusion/MiniVMac-Amiga68k
#
# Legal/publication model:
#   - complete corresponding patched source for all 3 built variants in repo
#   - exact build/patch scripts in repo
#   - GPLv2 license + modification/provenance notices in repo
#   - verified V0.5.19 core binaries + V0.5.20 MiniVMacShared attached to GitHub Release v0.5.20
#   - exact source archive attached to the same release
#   - NO Macintosh ROMs or OS disk images
#   - NO Amiga ROMs/Kickstart images
#   - NO user disk images
#   - NO compiler/SDK binaries redistributed
#
# This script does NOT alter /opt/amiga.

set -Eeuo pipefail

VERSION="0.5.20"
CORE_VERSION="0.5.19"
TAG="v${VERSION}"
REPO="futureretrofusion/MiniVMac-Amiga68k"
UPSTREAM_REPO="https://github.com/ryandesign/minivmac"
UPSTREAM_COMMIT="cee5685e76d3953cfdfcc83b937b13d7de2383f8"
UPSTREAM_VERSION="36.04"

WORKROOT="$HOME/Documents/Amiga/minivmac-36.04-amiga-full-v0_4-20260821_205700"
CORE_BUILD_PACKAGE="$HOME/Downloads/Mini_vMac_Amiga68k_V0_5_19_Verified_GAS239_Native_Build"
BRIDGE_PACKAGE="${MINIVMAC_V0520_BRIDGE_PACKAGE:-}"
BRIDGE_ZIP="${MINIVMAC_V0520_BRIDGE_ZIP:-$HOME/Downloads/Mini_vMac_Amiga68k_V0_5_20_Shared_HFS_Folder_Bridge.zip}"
SHARED_BIN="${MINIVMAC_V0520_SHARED_BIN:-}"
FORWARD_FIX="$HOME/Downloads/FRF_FORWARD_FIX_PRE_REGRESSION_ASSEMBLER_ONLY.sh"
REPO_DIR="$HOME/Documents/GitHub/MiniVMac-Amiga68k"

EXPECTED_GCC_SUBSTR="m68k-amigaos-gcc (GCC) 6.5.0b 20260807212032"
EXPECTED_AS_SUBSTR="GNU assembler (GNU Binutils) 2.39.0.241223-114644"
BINUTILS_COMMIT="472f16ba0ad9ed551a92dd8a7c6b8fbe9bc98a4e"

STAMP="$(date +%Y%m%d_%H%M%S)"
TMP="$(mktemp -d /tmp/minivmac-github-publish.XXXXXX)"
STAGE="$TMP/MiniVMac-Amiga68k"
REPORT="$HOME/Documents/Amiga/MINIVMAC_GITHUB_PUBLISH_${STAMP}.txt"

mkdir -p "$(dirname "$REPORT")"
exec > >(tee -a "$REPORT") 2>&1

say(){ printf '%s\n' "$*"; }
die(){ say ""; say "ERROR: $*"; say "Nothing was pushed after the failed gate."; say "Report: $REPORT"; exit 1; }
cleanup(){ rm -rf "$TMP"; }
trap cleanup EXIT

say "============================================================"
say "Mini vMac AmigaOS 68k V0.5.20 — GPLv2 GitHub Publisher V3"
say "============================================================"
say "Repository : $REPO"
say "Workspace  : $WORKROOT"
say "Local repo : $REPO_DIR"
say ""

for cmd in git gh rsync sha256sum find grep sed awk file tar unzip; do
    command -v "$cmd" >/dev/null 2>&1 || die "required command missing: $cmd"
done

gh auth status >/dev/null 2>&1 || die "GitHub CLI is not authenticated"

[[ -d "$WORKROOT" ]] || die "Mini vMac workspace missing: $WORKROOT"
[[ -d "$CORE_BUILD_PACKAGE" ]] || die "V0.5.19 core build package missing: $CORE_BUILD_PACKAGE"
[[ -f "$CORE_BUILD_PACKAGE/LICENSE" ]] || die "GPLv2 LICENSE missing from V0.5.19 core build package"
[[ -f "$CORE_BUILD_PACKAGE/COPYING.txt" ]] || die "COPYING.txt missing from V0.5.19 core build package"
[[ -f "$CORE_BUILD_PACKAGE/build_minivmac_amiga68k_v0_5_19_all_variants_verified_gas239.sh" ]] ||
    die "V0.5.19 core builder missing"

# Locate the V0.5.20 shared-HFS bridge source package. The user can override
# auto-detection with MINIVMAC_V0520_BRIDGE_PACKAGE=/path/to/package.
resolve_bridge_package(){
    local candidate

    if [[ -n "$BRIDGE_PACKAGE" && -d "$BRIDGE_PACKAGE" ]]; then
        return 0
    fi

    for candidate in \
        "$HOME/Downloads/Mini_vMac_Amiga68k_V0_5_20_Shared_HFS_Folder_Bridge" \
        "$HOME/Documents/Amiga/Mini_vMac_Amiga68k_V0_5_20_Shared_HFS_Folder_Bridge"; do
        if [[ -d "$candidate" ]]; then
            BRIDGE_PACKAGE="$candidate"
            return 0
        fi
    done

    if [[ -f "$BRIDGE_ZIP" ]]; then
        BRIDGE_PACKAGE="$TMP/bridge-package"
        mkdir -p "$BRIDGE_PACKAGE"
        unzip -q "$BRIDGE_ZIP" -d "$BRIDGE_PACKAGE"
        # Unwrap a single top-level directory when the ZIP has one.
        local dirs files
        dirs="$(find "$BRIDGE_PACKAGE" -mindepth 1 -maxdepth 1 -type d | wc -l | tr -d ' ')"
        files="$(find "$BRIDGE_PACKAGE" -mindepth 1 -maxdepth 1 -type f | wc -l | tr -d ' ')"
        if [[ "$dirs" == "1" && "$files" == "0" ]]; then
            BRIDGE_PACKAGE="$(find "$BRIDGE_PACKAGE" -mindepth 1 -maxdepth 1 -type d | head -1)"
        fi
        return 0
    fi

    return 1
}

resolve_bridge_package || die "V0.5.20 shared-HFS bridge package not found; set MINIVMAC_V0520_BRIDGE_PACKAGE or place the ZIP in ~/Downloads"

say "Bridge src: $BRIDGE_PACKAGE"

# Require real source/build material, not merely a previously built executable.
find "$BRIDGE_PACKAGE" -type f \( -iname '*.c' -o -iname '*.h' -o -iname '*.sh' -o -iname '*.py' \) -print -quit | grep -q . ||
    die "V0.5.20 bridge package contains no C/header/script source"

grep -RIl --exclude='*.hfv' --exclude='*.zip' -- '--shared' "$BRIDGE_PACKAGE" 2>/dev/null |
    awk 'NR==1{found=1} END{exit !found}' ||
    die "V0.5.20 bridge package does not expose the expected --shared interface"

# Locate the verified bridge executable used as a release asset. It is NOT
# copied into the Git source tree.
if [[ -z "$SHARED_BIN" ]]; then
    for candidate in \
        "$HOME/Documents/Amiga/MiniVMacShared_V0_5_20/bin/MiniVMacShared" \
        "$BRIDGE_PACKAGE/bin/MiniVMacShared" \
        "$BRIDGE_PACKAGE/MiniVMacShared"; do
        if [[ -s "$candidate" ]]; then
            SHARED_BIN="$candidate"
            break
        fi
    done
fi
[[ -n "$SHARED_BIN" && -s "$SHARED_BIN" ]] ||
    die "MiniVMacShared V0.5.20 executable not found; set MINIVMAC_V0520_SHARED_BIN=/path/to/MiniVMacShared"
SHARED_DESC="$(file -b "$SHARED_BIN" 2>/dev/null || true)"
case "$SHARED_DESC" in
    *shell\ script*|*ASCII\ text*|*Unicode\ text*)
        die "MiniVMacShared release asset looks like text rather than a compiled Amiga executable: $SHARED_DESC"
        ;;
esac
say "Bridge bin: $SHARED_BIN"
say "Bridge type: $SHARED_DESC"

CC="${MINIVMAC_CC:-/opt/amiga/bin/m68k-amigaos-gcc}"
[[ -x "$CC" ]] || die "Amiga GCC missing: $CC"
GCCVER="$("$CC" --version | head -1)"
ASPATH="$("$CC" -print-prog-name=as)"
[[ -x "$ASPATH" ]] || die "GCC-resolved assembler missing: $ASPATH"
ASVER="$("$ASPATH" --version 2>&1 | head -1)"

say "Compiler : $GCCVER"
say "Assembler: $ASVER"
[[ "$GCCVER" == *"$EXPECTED_GCC_SUBSTR"* ]] || die "unexpected GCC generation"
[[ "$ASVER" == *"$EXPECTED_AS_SUBSTR"* ]] || die "unexpected assembler generation"

latest_variant(){
    local stem="$1"
    find "$WORKROOT" -maxdepth 1 -type d -name "${stem}_V0_5_19_PauseGate_*" -print \
        | sort | tail -n 1
}

PLUS_SRC="$(latest_variant PlusFull)"
II16_SRC="$(latest_variant MacII16)"
II256_SRC="$(latest_variant MacII256)"

[[ -n "$PLUS_SRC" && -d "$PLUS_SRC" ]] || die "patched Mac Plus V0.5.19 core source tree not found"
[[ -n "$II16_SRC" && -d "$II16_SRC" ]] || die "patched Mac II 16 V0.5.19 core source tree not found"
[[ -n "$II256_SRC" && -d "$II256_SRC" ]] || die "patched Mac II 256 V0.5.19 core source tree not found"

say ""
say "Patched source trees:"
say "  Mac Plus : $PLUS_SRC"
say "  Mac II16 : $II16_SRC"
say "  Mac II256: $II256_SRC"

BIN_PLUS="$WORKROOT/bin/MiniVMacPlusAmiga68k.V0_5_19_060FPU_RTGFullscreen_MouseGrab_PauseGate_GAS239"
BIN_II16="$WORKROOT/bin/MiniVMacII16Amiga68k.V0_5_19_060FPU_RTGFullscreen_MouseGrab_PauseGate_GAS239"
BIN_II256="$WORKROOT/bin/MiniVMacII256Amiga68k.V0_5_19_060FPU_RTGFullscreen_MouseGrab_PauseGate_GAS239"

for b in "$BIN_PLUS" "$BIN_II16" "$BIN_II256"; do
    [[ -s "$b" ]] || die "verified V0.5.19 binary missing: $b"
done

# GPLv2 section 2(a) compliance gate: the V0.5.19 builder adds a prominent
# changed/date notice to the two upstream files modified by the FRF port chain.
for tree in "$PLUS_SRC" "$II16_SRC" "$II256_SRC"; do
    for f in "$tree/src/OSGLUAMG.c" "$tree/src/SONYEMDV.c"; do
        [[ -f "$f" ]] || die "corresponding source file missing: $f"
        grep -Fq "Modified for the Future Retro Fusion AmigaOS 68k port; changed 2026-08-22" "$f" ||
            die "GPLv2 section 2(a) modification notice missing: $f"
        grep -Fq "GNU GPL version 2 only" "$f" ||
            die "GPLv2 licensing notice missing from modified file: $f"
    done
done

mkdir -p \
    "$STAGE/source" \
    "$STAGE/build" \
    "$STAGE/tools" \
    "$STAGE/LICENSES" \
    "$STAGE/release"

copy_source_tree(){
    local src="$1"
    local dst="$2"

    mkdir -p "$dst"
    rsync -a \
        --exclude='.git/' \
        --exclude='bin/' \
        --exclude='obj/' \
        --exclude='build/' \
        --exclude='bld-*/' \
        --exclude='*.o' \
        --exclude='*.obj' \
        --exclude='*.a' \
        --exclude='*.so' \
        --exclude='*.dll' \
        --exclude='*.exe' \
        --exclude='*.log' \
        --exclude='*.map' \
        --exclude='setup_t_amiga_v04' \
        --exclude='setup_t_amiga_v043' \
        --exclude='MiniVMacPlusAmiga68k' \
        --exclude='MiniVMacII16Amiga68k' \
        --exclude='MiniVMacII256Amiga68k' \
        --exclude='*.ROM' \
        --exclude='*.rom' \
        --exclude='*.dsk' \
        --exclude='*.DSK' \
        --exclude='*.img' \
        --exclude='*.IMG' \
        --exclude='*.hfv' \
        --exclude='*.HFV' \
        --exclude='disk*.dsk' \
        --exclude='MacII.ROM' \
        --exclude='vMac.ROM' \
        "$src/" "$dst/"
}

say ""
say "Building complete corresponding-source repository..."
copy_source_tree "$PLUS_SRC"  "$STAGE/source/MacPlus"
copy_source_tree "$II16_SRC"  "$STAGE/source/MacII16"
copy_source_tree "$II256_SRC" "$STAGE/source/MacII256"

# Stage the complete V0.5.20 bridge package as source while explicitly omitting
# generated media/archive payloads. A later file(1) pass removes any compiled
# executable that survived under an unexpected name.
mkdir -p "$STAGE/shared-hfs-bridge"
rsync -a \
    --exclude='.git/' \
    --exclude='*.zip' \
    --exclude='*.tar' \
    --exclude='*.tar.gz' \
    --exclude='*.tgz' \
    --exclude='*.ROM' \
    --exclude='*.rom' \
    --exclude='*.dsk' \
    --exclude='*.DSK' \
    --exclude='*.img' \
    --exclude='*.IMG' \
    --exclude='*.hfv' \
    --exclude='*.HFV' \
    --exclude='*.iso' \
    "$BRIDGE_PACKAGE/" "$STAGE/shared-hfs-bridge/"

# Strip generated compiled artefacts that may survive under unexpected names.
# This is based on file type, not executable permission, so text scripts stay.
say "Pruning generated compiled artefacts from staged source..."
PRUNED="$TMP/pruned-compiled-artifacts.txt"
: > "$PRUNED"
while IFS= read -r -d '' f; do
    desc="$(file -b "$f" 2>/dev/null || true)"
    case "$desc" in
        *ELF*|*AmigaOS*executable*|*loadseg*executable*|*MS-DOS*executable*)
            printf '%s : %s\n' "$f" "$desc" >> "$PRUNED"
            rm -f "$f"
            ;;
    esac
done < <(find "$STAGE/source" "$STAGE/shared-hfs-bridge" -type f -print0)

if [[ -s "$PRUNED" ]]; then
    cat "$PRUNED"
else
    say "  no compiled artefacts required pruning"
fi

# Exact build and patch controls used for the verified V0.5.19 emulator core.
cp -a "$CORE_BUILD_PACKAGE/build_minivmac_amiga68k_v0_5_19_all_variants_verified_gas239.sh" "$STAGE/build/"
cp -a "$CORE_BUILD_PACKAGE/audit_amiga_toolchain_v0519.sh" "$STAGE/build/"
cp -a "$CORE_BUILD_PACKAGE"/patch_*.py "$STAGE/build/"
cp -a "$CORE_BUILD_PACKAGE/tools/FULL_EXTRACT_AND_BUILD.txt" "$STAGE/build/"

if [[ -f "$FORWARD_FIX" ]]; then
    cp -a "$FORWARD_FIX" "$STAGE/tools/"
fi

# Preserve this exact V0.5.20 publisher in the repository.
cp -a "$0" "$STAGE/tools/$(basename "$0")"

cp -a "$CORE_BUILD_PACKAGE/COPYING.txt" "$STAGE/COPYING"
cp -a "$CORE_BUILD_PACKAGE/COPYING.txt" "$STAGE/LICENSES/GPL-2.0-only.txt"

cat > "$STAGE/.gitignore" <<'EOF'
# Macintosh ROMs / copyrighted system software
*.ROM
*.rom
MacII.ROM
vMac.ROM

# Disk images / user media
*.dsk
*.DSK
disk*.dsk
*.img
*.IMG
*.hfv
*.HFV
*.iso

# Amiga ROM/Kickstart payloads
kick*.rom
Kickstart*
kickstart*

# Build products (root /build contains source-control scripts and is retained)
/source/**/bin/
/source/**/obj/
/source/**/bld-*/
/shared-hfs-bridge/bin/
/shared-hfs-bridge/obj/
/shared-hfs-bridge/bld-*/
*.o
*.obj
*.a
*.so
*.dll
*.exe
*.map
*.log

# Local/editor
.DS_Store
*~
*.swp
EOF

cat > "$STAGE/README.md" <<EOF
# Mini vMac for AmigaOS 68k

Native AmigaOS 68k port work based on **Mini vMac ${UPSTREAM_VERSION}**.

Upstream project: ${UPSTREAM_REPO}  
Pinned upstream revision: \`${UPSTREAM_COMMIT}\`

This repository contains the complete corresponding source for the verified
**V${CORE_VERSION}** AmigaOS 68k emulator core plus the **V${VERSION}**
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

Launch the verified Mini vMac core through \`MiniVMacShared\` and pass \`--shared <AmigaDOS drawer>\` plus an optional \`--shared-name\`. The bridge presents a normal writable HFS disk to the Macintosh and synchronizes back on clean exit. Runtime \`.hfv\` files are deliberately not stored in this repository.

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

The verified V${VERSION} build uses:

- \`${EXPECTED_GCC_SUBSTR}\`
- \`${EXPECTED_AS_SUBSTR}\`
- AmigaPorts/binutils-gdb commit \`${BINUTILS_COMMIT}\`

The repository contains source; verified executables are published as
GitHub Release assets alongside an exact source archive.
EOF

cat > "$STAGE/NOTICE.md" <<EOF
# Notices and modification statement

## Upstream

Mini vMac ${UPSTREAM_VERSION}  
Upstream: ${UPSTREAM_REPO}  
Pinned revision: ${UPSTREAM_COMMIT}

Mini vMac upstream files contain copyright notices for Paul C. Pratt and
other contributors as applicable. Those notices are retained in the source.

Upstream source files state redistribution/modification under version 2 of
the GNU General Public License. The full license text is in \`COPYING\`.

## Future Retro Fusion AmigaOS 68k derivative

AmigaOS 68k port modifications in this release were changed through
2026-08-22 and are distributed as part of the Mini vMac derivative under
GNU GPL version 2 only.

The V${VERSION} build process explicitly places a prominent modification/date
notice into modified upstream files including:

- \`src/OSGLUAMG.c\`
- \`src/SONYEMDV.c\`

The three directories under \`source/\` are the corresponding patched source
snapshots for the three released executables.

## Not included

This repository and its releases do not distribute:

- Macintosh ROM images
- Mac OS installation/system disk images
- user disk images
- Amiga Kickstart/ROM images
- proprietary Amiga SDKs
- compiler/toolchain binaries
- Picasso96/CyberGraphX runtime binaries
- AHI runtime binaries

External build dependencies remain subject to their own licenses.
EOF

cat > "$STAGE/SOURCE_PROVENANCE.md" <<EOF
# Source provenance

| Item | Value |
|---|---|
| Upstream project | Mini vMac |
| Upstream version | ${UPSTREAM_VERSION} |
| Upstream repository | ${UPSTREAM_REPO} |
| Pinned revision | \`${UPSTREAM_COMMIT}\` |
| Derivative | Future Retro Fusion AmigaOS 68k port |
| Release | V${VERSION} |
| Verified emulator core | V${CORE_VERSION} |

## Corresponding-source layout

- \`source/MacPlus/\` — patched source corresponding to the Mac Plus core build
- \`source/MacII16/\` — patched source corresponding to the 16-colour Mac II core build
- \`source/MacII256/\` — patched source corresponding to the 256-colour Mac II core build
- \`build/\` — exact V0.5.19 core patch/build/audit scripts retained by V0.5.20
- \`shared-hfs-bridge/\` — V0.5.20 MiniVMacShared bridge source/build controls and retained dependency notices
- \`tools/\` — publisher/toolchain recovery/provenance helpers
- \`release/\` — hashes and build environment record

The three emulator source snapshots correspond to the verified V0.5.19 core.
V0.5.20 layers the shared-HFS bridge around that unchanged core.
EOF
cat > "$STAGE/MODIFICATIONS.md" <<'EOF'
# AmigaOS 68k modifications

V0.5.20 keeps the verified V0.5.19 Mini vMac emulator core unchanged and
adds the `MiniVMacShared` host-side shared-folder bridge.

Core functionality retained from V0.5.19 includes:

- AmigaOS 68k host glue and native application startup
- CyberGraphX/P96 RTG display handling
- native planar/PAL display path
- ASL screen-mode requester integration
- RTG fullscreen/windowed switching
- keyboard and mouse event mapping
- explicit mouse capture/release
- AHI audio
- timer.device / EClock timing
- numbered raw disk images and per-slot host paths
- mounted-mask acknowledgement for guest disk state
- multi-instance and instance-directory support
- read-only disk mode
- hard host pause/resume gate
- GCC6/current NDK timeval compatibility
- host hotkeys implemented as Ctrl + Left Alt chords
- 68060 + 68881 build profile

V0.5.20 adds:

- `MiniVMacShared` launch wrapper
- `--shared <AmigaDOS drawer>` selection
- `--shared-name <Mac disk name>`
- conversion/synchronization through a writable HFS volume
- clean-exit synchronization back to AmigaDOS
- host-side change/conflict protection
- crash recovery from the retained HFS state
- metadata/resource-fork sidecar handling when provided by the bridge package

This is a synchronized bridge, not a live passthrough filesystem. Runtime HFS
images and user data are explicitly excluded from the repository and release.
EOF
cat > "$STAGE/BUILDING.md" <<EOF
# Building V${VERSION}

## Emulator core

V0.5.20 deliberately retains the verified V0.5.19 emulator core. The three
corresponding patched source snapshots are in \`source/\`.

Verified core cross toolchain:

\`\`\`text
${GCCVER}
${ASVER}
Assembler source:
  https://github.com/AmigaPorts/binutils-gdb
  ${BINUTILS_COMMIT}
\`\`\`

The Binutils 2.39 assembler is intentional. A newer Binutils 2.46 assembler
was observed to reject valid generated m68k code with \`invalid byte branch
offset\`. The 2.39 assembler was verified against the exact previously failing
Mini vMac assembly.

The V0.5.19 core build/patch/audit scripts are retained in \`build/\`.

## V0.5.20 shared-HFS bridge

The complete staged bridge package is under \`shared-hfs-bridge/\`. Its own
build script and any vendored third-party source/license notices are retained
there. Generated executables, HFS images and user data are not part of the Git
tree.

The expected runtime interface is:

\`\`\`text
MiniVMacShared --emulator <Mini vMac executable> --shared <AmigaDOS drawer> --shared-name AMIGA -- [Mini vMac options]
\`\`\`

## External dependencies

The Amiga cross compiler, AmigaOS NDK/header environment, AHI development
headers and RTG/P96/CyberGraphX development interfaces are not bundled here.
They must be installed separately under their respective licenses.

No ROM or guest operating-system image is needed to compile the emulator.
EOF
cat > "$STAGE/THIRD_PARTY_NOTICES.md" <<'EOF'
# Third-party notices

## Mini vMac

Mini vMac is copyright its upstream authors, including Paul C. Pratt as
identified in the individual source files.

License: GNU General Public License version 2.

Original copyright and license notices in upstream files are retained.

## Shared-HFS bridge dependencies

The V0.5.20 bridge package may contain third-party HFS/libhfs/hfsutils source.
All original copyright, COPYING and LICENSE material found in that package is
retained under `shared-hfs-bridge/` and governs those components. Do not remove
those notices when redistributing the corresponding source.

## Amiga build environment

This repository does not redistribute the AmigaOS NDK, AHI, Picasso96,
CyberGraphX, GCC, Binutils, libnix, newlib, or other development packages.
Those components are external build dependencies and remain under their
respective licenses.

## Apple ROM and operating-system software

No Apple Macintosh ROM or Mac OS software is distributed by this project.
The emulator user supplies required ROM/system media separately.
EOF
cat > "$STAGE/RELEASE_NOTES.md" <<EOF
# V${VERSION}

V0.5.20 keeps the verified V0.5.19 Mini vMac AmigaOS 68k emulator core and
adds \`MiniVMacShared\`, a synchronized AmigaDOS-folder ↔ HFS hard-drive bridge. The emulator core is the proven V0.5.19 build; the bridge is the new V0.5.20 component.

The Macintosh can see a normal writable HFS volume backed by a selected local
Amiga drawer. On clean exit the bridge synchronizes changes back. Conflict
protection prevents silent overwrite if the Amiga-side drawer changed while
mounted, and retained HFS state can be used for recovery after an abnormal
exit.

Verified core build chain:

\`\`\`text
${GCCVER}
${ASVER}
\`\`\`

Release assets:

- MiniVMacPlusAmiga68k (verified V0.5.19 core)
- MiniVMacII16Amiga68k (verified V0.5.19 core)
- MiniVMacII256Amiga68k (verified V0.5.19 core)
- MiniVMacShared (V0.5.20 shared-folder bridge)
- exact V0.5.20 source archive generated from the release commit

No ROM, Mac OS image, Kickstart image, user disk image, or runtime \`.hfv\` is
included.
EOF
{
    echo "Mini vMac AmigaOS 68k V${VERSION} (verified core V${CORE_VERSION})"
    echo "Generated: $(date -Is)"
    echo
    echo "Compiler:"
    "$CC" --version | head -1
    echo
    echo "Assembler:"
    "$ASPATH" --version 2>&1 | head -2
    echo
    echo "Linker:"
    /opt/amiga/bin/m68k-amigaos-ld --version 2>&1 | head -2 || true
    echo
    echo "Assembler source commit:"
    echo "$BINUTILS_COMMIT"
} > "$STAGE/release/TOOLCHAIN_LOCK.txt"

{
    sha256sum "$BIN_PLUS"
    sha256sum "$BIN_II16"
    sha256sum "$BIN_II256"
    sha256sum "$SHARED_BIN"
} | sed -e "s#${WORKROOT}/bin/##" -e "s#${SHARED_BIN}#MiniVMacShared#" > "$STAGE/release/SHA256SUMS"

# --- Legal/safety audit before Git exists ---------------------------------

say ""
say "Running redistribution audit..."

FORBIDDEN="$TMP/forbidden.txt"
find "$STAGE" -type f \( \
    -iname '*.rom' -o -iname '*.dsk' -o -iname '*.img' -o -iname '*.hfv' \
    -o -iname '*.iso' -o -iname 'kickstart*' -o -iname 'kick*.rom' \
\) -print > "$FORBIDDEN"

if [[ -s "$FORBIDDEN" ]]; then
    cat "$FORBIDDEN"
    die "forbidden ROM/disk payload found in publication tree"
fi
say "PASS: no ROM/disk payloads"

cmp -s "$STAGE/COPYING" "$STAGE/LICENSES/GPL-2.0-only.txt" ||
    die "GPL license copies differ"
say "PASS: GPLv2 license present"

for tree in MacPlus MacII16 MacII256; do
    grep -Fq "Modified for the Future Retro Fusion AmigaOS 68k port; changed 2026-08-22" \
        "$STAGE/source/$tree/src/OSGLUAMG.c" ||
        die "modification notice missing after source staging: $tree/OSGLUAMG.c"
    grep -Fq "Modified for the Future Retro Fusion AmigaOS 68k port; changed 2026-08-22" \
        "$STAGE/source/$tree/src/SONYEMDV.c" ||
        die "modification notice missing after source staging: $tree/SONYEMDV.c"
done
say "PASS: modified-file GPL notices retained"

# Sanity check: corresponding source remains after pruning.
for tree in MacPlus MacII16 MacII256; do
    [[ -f "$STAGE/source/$tree/src/OSGLUAMG.c" ]] ||
        die "Amiga host source missing after pruning: $tree"
    [[ -f "$STAGE/source/$tree/src/SONYEMDV.c" ]] ||
        die "disk source missing after pruning: $tree"
    [[ -d "$STAGE/source/$tree/setup" ]] ||
        die "setup source directory missing after pruning: $tree"
done
say "PASS: corresponding source retained after compiled-artifact pruning"

# V0.5.20 bridge must still be present and must retain its shared-folder API.
find "$STAGE/shared-hfs-bridge" -type f \( -iname '*.c' -o -iname '*.h' -o -iname '*.sh' -o -iname '*.py' \) -print -quit | grep -q . ||
    die "shared-HFS bridge source missing after pruning"
grep -RIl -- '--shared' "$STAGE/shared-hfs-bridge" 2>/dev/null |
    awk 'NR==1{found=1} END{exit !found}' ||
    die "shared-HFS bridge --shared interface missing after pruning"
say "PASS: V0.5.20 shared-HFS bridge source retained"

# If hfsutils/libhfs source is actually vendored into the release tree, require
# its license/copying material to be present as well. (A build script that only
# downloads it later does not trigger this gate.)
if find "$STAGE/shared-hfs-bridge" -type f \
        \( -path '*/hfsutils/*' -o -path '*/libhfs/*' \) \
        \( -iname '*.c' -o -iname '*.h' \) -print |
        awk 'NR==1{found=1} END{exit !found}'; then
    find "$STAGE/shared-hfs-bridge" -type f \
        \( -iname 'COPYING*' -o -iname 'LICENSE*' -o -iname 'COPYRIGHT*' \) -print |
        awk 'NR==1{found=1} END{exit !found}' ||
        die "vendored HFS/libhfs source found without retained license/copyright material"
    say "PASS: vendored HFS dependency notices retained"
fi

# Disallow compiled program/object payloads inside the Git tree.
# Shell/Python scripts can of course be executable text.
BAD_BIN="$TMP/bad-binaries.txt"
: > "$BAD_BIN"
while IFS= read -r -d '' f; do
    desc="$(file -b "$f" 2>/dev/null || true)"
    case "$desc" in
        *ELF*|*AmigaOS*executable*|*loadseg*executable*|*MS-DOS*executable*)
            printf '%s : %s\n' "$f" "$desc" >> "$BAD_BIN"
            ;;
    esac
done < <(find "$STAGE" -type f -print0)

if [[ -s "$BAD_BIN" ]]; then
    cat "$BAD_BIN"
    die "compiled binary unexpectedly present in Git source tree"
fi
say "PASS: Git tree is source/documentation only (compiled artefacts stripped)"

# --- Local Git repository --------------------------------------------------

say ""
say "Preparing local repository..."

if [[ -e "$REPO_DIR" ]]; then
    if [[ -d "$REPO_DIR/.git" ]]; then
        # Safe only if it is already the intended repo and clean.
        EXISTING_REMOTE="$(git -C "$REPO_DIR" remote get-url origin 2>/dev/null || true)"
        case "$EXISTING_REMOTE" in
            *github.com/futureretrofusion/MiniVMac-Amiga68k*|git@github.com:futureretrofusion/MiniVMac-Amiga68k.git)
                ;;
            *)
                die "existing $REPO_DIR is not the intended GitHub repository"
                ;;
        esac
        [[ -z "$(git -C "$REPO_DIR" status --porcelain)" ]] ||
            die "existing local Git repository has uncommitted changes"
        rsync -a --delete --exclude='.git/' "$STAGE/" "$REPO_DIR/"
    else
        die "$REPO_DIR exists but is not a Git repository; refusing to overwrite it"
    fi
else
    mkdir -p "$REPO_DIR"
    rsync -a "$STAGE/" "$REPO_DIR/"
    git -C "$REPO_DIR" init -b main
fi

git -C "$REPO_DIR" config user.name >/dev/null 2>&1 ||
    git -C "$REPO_DIR" config user.name "Future Retro Fusion"
git -C "$REPO_DIR" config user.email >/dev/null 2>&1 ||
    git -C "$REPO_DIR" config user.email "116543172+futureretrofusion@users.noreply.github.com"

git -C "$REPO_DIR" add -A

# Make sure publication-critical source/control paths actually reached the Git
# index. This catches .gitignore mistakes before any push occurs.
git -C "$REPO_DIR" ls-files --error-unmatch \
    source/MacPlus/src/OSGLUAMG.c \
    source/MacII16/src/OSGLUAMG.c \
    source/MacII256/src/OSGLUAMG.c \
    build/build_minivmac_amiga68k_v0_5_19_all_variants_verified_gas239.sh \
    >/dev/null || die "publication-critical core/build source is not tracked"

git -C "$REPO_DIR" ls-files shared-hfs-bridge/ |
    awk 'NR==1{found=1} END{exit !found}' ||
    die "shared-hfs-bridge source is not tracked"
say "PASS: publication-critical source/build/bridge files are tracked"

git -C "$REPO_DIR" commit -m "Release Mini vMac AmigaOS 68k V${VERSION}" || true

HEAD_SHA="$(git -C "$REPO_DIR" rev-parse HEAD)"
say "Local release commit: $HEAD_SHA"

# Final scan of what Git will publish.
if git -C "$REPO_DIR" ls-files | grep -Eiq \
    '(^|/)([^/]*\.(rom|dsk|img|hfv|iso)|kickstart[^/]*|kick[^/]*\.rom)$'; then
    git -C "$REPO_DIR" ls-files | grep -Ei \
        '(^|/)([^/]*\.(rom|dsk|img|hfv|iso)|kickstart[^/]*|kick[^/]*\.rom)$'
    die "forbidden file reached Git index"
fi
say "PASS: Git index ROM/disk exclusion"

# --- GitHub repository -----------------------------------------------------

say ""
say "Publishing GitHub repository..."

if gh repo view "$REPO" >/dev/null 2>&1; then
    # Repo exists now (possibly from a previous run). Require it to be empty or
    # already this project; never force-push unrelated history.
    if ! git -C "$REPO_DIR" remote get-url origin >/dev/null 2>&1; then
        git -C "$REPO_DIR" remote add origin "https://github.com/${REPO}.git"
    fi

    REMOTE_HEAD="$(git ls-remote "https://github.com/${REPO}.git" refs/heads/main | awk '{print $1}')"
    if [[ -n "$REMOTE_HEAD" ]]; then
        # If remote has history, fetch and require local to descend from it.
        git -C "$REPO_DIR" fetch origin main
        git -C "$REPO_DIR" merge-base --is-ancestor origin/main HEAD ||
            die "remote repo has unrelated/non-ancestor history; refusing to overwrite it"
    fi
else
    gh repo create "$REPO" \
        --public \
        --description "Mini vMac 36.04 native AmigaOS 68k port — RTG, AHI, ASL, 68060, shared HFS folder bridge" \
        --source "$REPO_DIR" \
        --remote origin
fi

git -C "$REPO_DIR" push -u origin main

# --- Release assets --------------------------------------------------------

say ""
say "Creating exact source archive and release assets..."

SRC_TGZ="$TMP/MiniVMac-Amiga68k-${TAG}-source.tar.gz"
git -C "$REPO_DIR" archive \
    --format=tar.gz \
    --prefix="MiniVMac-Amiga68k-${TAG}/" \
    -o "$SRC_TGZ" HEAD

SRC_SHA="$(sha256sum "$SRC_TGZ" | awk '{print $1}')"
say "Source archive SHA256: $SRC_SHA"

RELEASE_BODY="$TMP/release-notes.md"
cp "$REPO_DIR/RELEASE_NOTES.md" "$RELEASE_BODY"
cat >> "$RELEASE_BODY" <<EOF

## Source and licensing

Complete corresponding source is available in this repository and in the
attached source archive.

Mini vMac/FRF derivative license: GNU GPL version 2 only. Third-party source,
when included, retains its original compatible license notices.

No Macintosh ROM, Mac OS disk, Amiga Kickstart ROM, or user disk image is
included.

Source archive SHA256:

\`\`\`text
${SRC_SHA}  $(basename "$SRC_TGZ")
\`\`\`
EOF

if gh release view "$TAG" -R "$REPO" >/dev/null 2>&1; then
    die "GitHub Release $TAG already exists; refusing to replace release assets"
fi

gh release create "$TAG" \
    "$BIN_PLUS#Mini vMac Plus AmigaOS 68k core V${CORE_VERSION}" \
    "$BIN_II16#Mini vMac II 16-colour AmigaOS 68k core V${CORE_VERSION}" \
    "$BIN_II256#Mini vMac II 256-colour AmigaOS 68k core V${CORE_VERSION}" \
    "$SHARED_BIN#MiniVMacShared V${VERSION} synchronized HFS folder bridge" \
    "$SRC_TGZ#Complete corresponding source V${VERSION}" \
    --repo "$REPO" \
    --title "Mini vMac AmigaOS 68k V${VERSION}" \
    --notes-file "$RELEASE_BODY"

say ""
say "============================================================"
say "GITHUB PUBLICATION COMPLETE"
say "============================================================"
say "Repository: https://github.com/$REPO"
say "Release   : https://github.com/$REPO/releases/tag/$TAG"
say "Commit    : $HEAD_SHA"
say ""
say "Published:"
say "  complete corresponding source for all 3 variants"
say "  GPLv2 license and notices"
say "  exact build/patch scripts"
say "  toolchain provenance"
say "  3 verified V0.5.19 core binaries"
say "  MiniVMacShared V0.5.20 bridge binary"
say "  exact Git source archive"
say ""
say "Explicitly excluded:"
say "  ROMs / Kickstart / Mac OS / disk images / user media / runtime HFS images"
say "  SDK and compiler binaries"
say ""
say "Report: $REPORT"
