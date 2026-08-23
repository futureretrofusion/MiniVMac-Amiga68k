#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Future Retro Fusion modifications/build tooling for Mini vMac.
# Changed: 2026-08-22.
# This file is distributed under GNU GPL version 2 only.

set -Eeuo pipefail

SCRIPT_DIR="$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)"
WORKROOT="${1:-$HOME/Documents/Amiga/minivmac-36.04-amiga-full-v0_4-20260821_205700}"
REAL_CC="${CC68K:-/opt/amiga/bin/m68k-amigaos-gcc}"
CC68K="$REAL_CC"
RTG_PATCH="$SCRIPT_DIR/patch_v054_rtg_fullscreen.py"
EXPECTED_AS_VERSION="2.39.0.241223-114644"
JOBS="${JOBS:-2}"
STAMP="$(date +%Y%m%d_%H%M%S)"

frf_error_trap() {
    local rc=$?
    printf 'ERROR: V0.5.19 builder aborted at line %s (exit %s): %s\n'         "${BASH_LINENO[0]:-?}" "$rc" "${BASH_COMMAND:-unknown}" >&2
    exit "$rc"
}
trap frf_error_trap ERR

[[ -d "$WORKROOT" ]] || {
    echo "ERROR: workspace not found: $WORKROOT" >&2
    exit 1
}
[[ -x "$REAL_CC" ]] || { echo "ERROR: real compiler missing: $REAL_CC" >&2; exit 1; }
[[ -r "$RTG_PATCH" ]] || { echo "ERROR: RTG fullscreen patch missing: $RTG_PATCH" >&2; exit 1; }
command -v python3 >/dev/null 2>&1 || {
    echo "ERROR: python3 missing" >&2
    exit 1
}

REPORT="$WORKROOT/V0_5_19_ALL_VARIANTS_PATCHCHAIN_REPORT_$STAMP.txt"
: > "$REPORT"
say() { echo "$*" | tee -a "$REPORT"; }

say "=== Mini vMac AmigaOS 68k V0.5.19 ALL VARIANTS / VERIFIED GAS 2.39 NATIVE BUILD ==="
say "Workspace: $WORKROOT"
say ""
say "Source variants are cloned; originals are never modified."
say "V0.5.19 uses the repaired native path: current GCC 6.5.0b -> verified GNU as 2.39 -> current linker/libnix. No generated-assembly rewriting."
say "The pause implementation remains the V0.5.8 authoritative WaitForNextTick gate."
say ""
say "Startup phase 1/3: static RTG patch"
say "  patch: $RTG_PATCH"
python3 -m py_compile "$RTG_PATCH" || {
    say "FAIL: static RTG patch Python syntax"
    exit 1
}
say "  static RTG patch syntax: PASS"
say "Startup phase 2/3: compiler compatibility preflight"

# V0.5.19 verified native GCC/GAS2.39 profile.
PERF_FLAGS_O2="-O2 -m68060 -m68881 -fomit-frame-pointer -fno-strict-aliasing -noixemul -DAMIGA=1 -D__AMIGA__=1 -D__USE_INLINE__=1 -DFRF_HAVE_ASL=1 -DFRF_HAVE_AHI=1"
PERF_FLAGS_OS="$PERF_FLAGS_O2"
PERF_LDFLAGS="-noixemul -m68060 -m68881"

clone_clean() {
    local src="$1" dst="$2"
    rm -rf "$dst"
    mkdir -p "$dst"
    tar -C "$src"         --exclude='./bld-*'         --exclude='./AMIGA68K_*'         --exclude='./V0_*REPORT*'         --exclude='./MiniVMac*Amiga68k'         --exclude='./MiniVMac*Amiga68k.*'         -cf - . | tar -C "$dst" -xf -
}

ensure_sony_mount_ack() {
    local src="$1"
    python3 - "$src" <<'PY'
from pathlib import Path
import sys

p = Path(sys.argv[1])
s = p.read_text()

if "FRF_V042F_SONY_MOUNT_ACK_FIX" in s:
    raise SystemExit(0)

inc = '#include "SONYEMDV.h"\n'
if inc not in s:
    raise SystemExit("SONYEMDV include anchor not found")
s = s.replace(inc, '''#include "SONYEMDV.h"

/* FRF_V042F_SONY_MOUNT_ACK_FIX */
#if defined(AMIGA) || defined(__AMIGA__)
#include <stdio.h>
#endif
''', 1)

old = '''\t\t\t{
\t\t\t\tvSonyMountedMask |= ((ui5b)1 << i);

\t\t\t\tImageDataOffset[i] = DataOffset;
\t\t\t\tImageDataSize[i] = DataSize;
'''
new = '''\t\t\t{
\t\t\t\t/* Host image prepared; guest has not acknowledged mount yet. */
\t\t\t\tImageDataOffset[i] = DataOffset;
\t\t\t\tImageDataSize[i] = DataSize;
'''
if old not in s:
    raise SystemExit("Sony premature mounted-mask anchor not found")
s = s.replace(old, new, 1)

old = '''\t\tput_vm_byte(dvl + kWriteProt, data >> 16);
\t\tput_vm_byte(dvl + kDiskInPlace, 0x01); /* Drive Disk Inserted */

\t\tput_vm_long(p + ExtnDat_params + 4, i + 1);
'''
new = '''\t\tput_vm_byte(dvl + kWriteProt, data >> 16);
\t\tput_vm_byte(dvl + kDiskInPlace, 0x01); /* Drive Disk Inserted */

\t\tvSonyMountedMask |= ((ui5b)1 << i);

#if defined(AMIGA) || defined(__AMIGA__)
\t\tfprintf(stderr,
\t\t\t"MiniVMac-Sony V0.4.2f: ACK mount slot=%u inserted=%08lx mounted=%08lx\\n",
\t\t\t(unsigned)i,
\t\t\t(unsigned long)vSonyInsertedMask,
\t\t\t(unsigned long)vSonyMountedMask);
#endif

\t\tput_vm_long(p + ExtnDat_params + 4, i + 1);
'''
if old not in s:
    raise SystemExit("Sony_Mount acknowledgement anchor not found")
s = s.replace(old, new, 1)

old = '''\t\t\t\tDiskInsertedPsuedoException(MountCallBack, data);

#if IncludeSonyRawMode
'''
new = '''#if defined(AMIGA) || defined(__AMIGA__)
\t\t\t\tfprintf(stderr,
\t\t\t\t\t"MiniVMac-Sony V0.4.2f: POST insert slot=%u inserted=%08lx mounted=%08lx\\n",
\t\t\t\t\t(unsigned)i,
\t\t\t\t\t(unsigned long)vSonyInsertedMask,
\t\t\t\t\t(unsigned long)vSonyMountedMask);
#endif
\t\t\t\tDiskInsertedPsuedoException(MountCallBack, data);

#if IncludeSonyRawMode
'''
if old not in s:
    raise SystemExit("Sony_Update post-event anchor not found")
s = s.replace(old, new, 1)

p.write_text(s)
PY
}

tag_variant() {
    local src="$1" label="$2"
    python3 - "$src" "$label" <<'PY'
from pathlib import Path
import re, sys
p = Path(sys.argv[1])
label = sys.argv[2]
s = p.read_text()
s = re.sub(
    r'(?m)^#define AMIGA_PORT_TAG ".*"$',
    '#define AMIGA_PORT_TAG "MiniVMac-Amiga68k V0.5.19 ' + label + '"',
    s, count=1)
p.write_text(s)
PY
}

reset_object_dirs() {
    local dst="$1"
    rm -rf "$dst"/bld-* 2>/dev/null || true
    local count=0
    while IFS= read -r objdir; do
        [[ -n "$objdir" ]] || continue
        mkdir -p "$dst/$objdir"
        count=$((count + 1))
    done < <(grep -oE 'bld-amiga-v04-[A-Za-z0-9_.-]+' "$dst/Makefile.amiga" | sort -u)
    (( count > 0 )) || return 1
    echo "$count"
}

build_variant() {
    local dirname="$1"
    local label="$2"
    local basename="$3"

    local src="$WORKROOT/$dirname"
    local dst="$WORKROOT/${dirname}_V0_5_19_PauseGate_$STAMP"
    local out="$WORKROOT/bin/${basename}.V0_5_19_060FPU_RTGFullscreen_MouseGrab_PauseGate_GAS239"
    local log="$dst/V0_5_19_BUILD.log"

    say ""
    say "------------------------------------------------------------"
    say "Building $label"
    say "Source: $src"

    if [[ ! -d "$src" ]]; then
        say "FAIL: source variant missing"
        return 1
    fi
    if [[ ! -f "$src/src/OSGLUAMG.c" || ! -f "$src/src/SONYEMDV.c" ]]; then
        say "FAIL: expected source files missing"
        return 1
    fi
    if ! grep -q 'FRF_V042E_PER_SLOT_PATH_FIX' "$src/src/OSGLUAMG.c"; then
        say "FAIL: $label does not contain V0.4.2e per-slot disk baseline"
        return 1
    fi

    clone_clean "$src" "$dst"

    if ! ensure_sony_mount_ack "$dst/src/SONYEMDV.c"; then
        say "FAIL: Sony mount-ack patch"
        return 1
    fi

    if ! python3 "$RTG_PATCH" "$dst/src/OSGLUAMG.c"; then
        say "FAIL: RTG fullscreen patch"
        return 1
    fi
    if ! grep -q 'FRF_V054_RTG_FULLSCREEN_SELECTOR' "$dst/src/OSGLUAMG.c"; then
        say "FAIL: RTG fullscreen marker missing immediately after patch"
        return 1
    fi

    if ! python3 "$SCRIPT_DIR/patch_v056_mousegrab.py" "$dst/src/OSGLUAMG.c"; then
        say "FAIL: V0.5.6 mouse-grab patch"
        return 1
    fi
    if ! grep -q 'FRF_V056_MOUSE_GRAB' "$dst/src/OSGLUAMG.c"; then
        say "FAIL: V0.5.6 mouse-grab marker missing immediately after patch"
        return 1
    fi

    if ! python3 "$SCRIPT_DIR/patch_v057_pause_multi.py" "$dst/src/OSGLUAMG.c"; then
        say "FAIL: V0.5.7 multi-instance prerequisite patch"
        return 1
    fi
    if ! grep -q 'FRF_V057_PAUSE_MULTI_INSTANCE' "$dst/src/OSGLUAMG.c"; then
        say "FAIL: V0.5.7 multi-instance marker missing immediately after patch"
        return 1
    fi

    if ! python3 "$SCRIPT_DIR/patch_v058_pause_gate.py" "$dst/src/OSGLUAMG.c"; then
        say "FAIL: V0.5.8 authoritative pause-gate patch"
        return 1
    fi
    if ! grep -q 'FRF_V058_HOST_PAUSE_GATE' "$dst/src/OSGLUAMG.c"; then
        say "FAIL: V0.5.8 pause-gate marker missing immediately after patch"
        return 1
    fi

    if ! python3 "$SCRIPT_DIR/patch_v0518_gcc6_header_compat.py" "$dst/src/OSGLUAMG.c"; then
        say "FAIL: V0.5.19 GCC6/current-NDK timeval compatibility patch"
        return 1
    fi
    if ! grep -q 'FRF_V0518_GCC6_HEADER_COMPAT' "$dst/src/OSGLUAMG.c"; then
        say "FAIL: V0.5.19 GCC6 header compatibility marker missing"
        return 1
    fi

    if ! python3 "$SCRIPT_DIR/patch_v0510_screenmode_hotkey_s.py" "$dst/src/OSGLUAMG.c"; then
        say "FAIL: V0.5.19 ScreenMode hotkey S patch"
        return 1
    fi
    if ! grep -q 'FRF_V0510_SCREENMODE_HOTKEY_S' "$dst/src/OSGLUAMG.c"; then
        say "FAIL: V0.5.19 ScreenMode hotkey marker missing immediately after patch"
        return 1
    fi
    # V0.5.19:
    # patch_v0510_screenmode_hotkey_s.py already validates the actual final
    # key block, including the nested `if (down)` form introduced by V0.5.7.
    # Do not duplicate that validation here with a formatting-sensitive check.
    say "  ScreenMode hotkey patch: PASS (Ctrl+LAlt+S)"

    # GPLv2 section 2(a): mark modified upstream files and record the change date.
    python3 - "$dst/src/OSGLUAMG.c" "$dst/src/SONYEMDV.c" <<'PYNOTICE'
from pathlib import Path
import sys
notice = "/* Modified for the Future Retro Fusion AmigaOS 68k port; changed 2026-08-22.\n * Distributed as part of this Mini vMac derivative under GNU GPL version 2 only.\n */\n"
for name in sys.argv[1:]:
    q=Path(name)
    data=q.read_text()
    if "Modified for the Future Retro Fusion AmigaOS 68k port; changed 2026-08-22" not in data:
        q.write_text(notice + data)
PYNOTICE

    tag_variant "$dst/src/OSGLUAMG.c" "$label"

    if ! grep -q 'FRF_V054_RTG_FULLSCREEN_SELECTOR' "$dst/src/OSGLUAMG.c"; then
        say "FAIL: RTG fullscreen patch marker missing"
        return 1
    fi
    if ! grep -q 'FRF_V056_MOUSE_GRAB' "$dst/src/OSGLUAMG.c"; then
        say "FAIL: V0.5.19 mouse-grab patch marker missing"
        return 1
    fi
    if ! grep -q 'FRF_V058_HOST_PAUSE_GATE' "$dst/src/OSGLUAMG.c"; then
        say "FAIL: V0.5.19 host pause-gate marker missing"
        return 1
    fi
    if ! grep -q 'FRF_V0518_GCC6_HEADER_COMPAT' "$dst/src/OSGLUAMG.c"; then
        say "FAIL: V0.5.19 GCC6/current-NDK header marker missing"
        return 1
    fi

    local count
    count="$(reset_object_dirs "$dst")" || {
        say "FAIL: no generated object directory found"
        return 1
    }
    say "Recreated $count object directory/directories"

    say "Compiler profile: O2 / 68060+68881 / native verified GNU as 2.39"
    set +e
    (
        cd "$dst"
        make -f Makefile.amiga -j"$JOBS" \
            CC68K="$CC68K" \
            FRF_HAVE_ASL=1 FRF_HAVE_AHI=1 \
            AMIGA_CFLAGS="$PERF_FLAGS_O2" \
            AMIGA_LDFLAGS="$PERF_LDFLAGS" \
            AMIGA_LIBS="-lamiga"
    ) >"$log" 2>&1
    rc=$?
    set -e


    if (( rc != 0 )); then
        say "FAIL: compile/link"
        if grep -q 'invalid byte branch offset' "$log"; then
            say "  ERROR: byte-branch regression reappeared despite verified GAS 2.39 baseline."
        fi
        grep -nEi \
            'fatal error:|error:|undefined reference|undeclared|implicit declaration|conflicting types|invalid byte branch offset' \
            "$log" | tail -n 180 | tee -a "$REPORT" || true
        say "Full log: $log"
        return 1
    fi

    local exe="$dst/$basename"
    if [[ ! -s "$exe" ]]; then
        say "FAIL: expected executable missing: $exe"
        return 1
    fi

    mkdir -p "$WORKROOT/bin"
    cp -a "$exe" "$out"

    say "PASS: $out"
    ls -lh "$out" | tee -a "$REPORT"
    sha256sum "$out" | tee -a "$REPORT"
    return 0
}

say ""
say "Toolchain baseline:"
say "  compiler : $REAL_CC"
AS_PATH="$("$REAL_CC" -print-prog-name=as 2>/dev/null || true)"
if [[ -z "$AS_PATH" || "$AS_PATH" == "as" ]]; then
    AS_PATH="/opt/amiga/m68k-amigaos/bin/as"
fi
[[ -x "$AS_PATH" ]] || {
    say "FAIL: GCC-resolved assembler is missing: $AS_PATH"
    exit 1
}
AS_VERSION="$("$AS_PATH" --version 2>&1 | head -1)"
say "  assembler: $AS_PATH"
say "  version  : $AS_VERSION"
if [[ "$AS_VERSION" != *"$EXPECTED_AS_VERSION"* ]]; then
    say "FAIL: expected verified assembler $EXPECTED_AS_VERSION"
    say "      refusing to build with an unverified assembler generation"
    exit 1
fi
say "  verified GAS baseline: PASS"

PREFLIGHT_DIR="$(mktemp -d /tmp/minivmac-amiga-preflight.XXXXXX)"
cleanup_preflight() { rm -rf "$PREFLIGHT_DIR"; }
trap cleanup_preflight EXIT

cat > "$PREFLIGHT_DIR/hardfpu.c" <<'EOF'
#include <math.h>
volatile double frf_hardfpu_value = 3.25;
int main(void) {
    volatile double x = frf_hardfpu_value * 2.0 + 1.0;
    return x > 0.0 ? 0 : 1;
}
EOF
if ! "$REAL_CC" -O2 -m68060 -m68881 -noixemul     "$PREFLIGHT_DIR/hardfpu.c" -o "$PREFLIGHT_DIR/hardfpu" -lamiga     >"$PREFLIGHT_DIR/hardfpu.log" 2>&1; then
    say "FAIL: required 68060+68881/libnix path is unhealthy"
    cat "$PREFLIGHT_DIR/hardfpu.log" | tee -a "$REPORT"
    exit 1
fi
say "  hard-FPU/libnix path: PASS"

python3 - "$PREFLIGHT_DIR/branches.c" <<'PYBR'
import sys
with open(sys.argv[1],"w") as f:
    f.write("volatile int g;\nint branch_test(int x){\n")
    for i in range(1600):
        f.write(f"if(x=={i}) x+=g+{i}; else if(x<{i}) x^={i}; else x-={i & 7};\n")
    f.write("return x;}\nint main(void){return branch_test(g);}\n")
PYBR

if ! "$REAL_CC" -O2 -m68060 -m68881 -noixemul     "$PREFLIGHT_DIR/branches.c" -o "$PREFLIGHT_DIR/branches" -lamiga     >"$PREFLIGHT_DIR/branches.log" 2>&1; then
    say "FAIL: branch-heavy GCC -> GAS -> link regression test"
    cat "$PREFLIGHT_DIR/branches.log" | tee -a "$REPORT"
    exit 1
fi
say "  branch-heavy native compile/link: PASS"

OLD_FAIL="$(find "$WORKROOT" -type f -name 'MINEM68K.frf-failed.s' -print 2>/dev/null | head -n 1 || true)"
if [[ -n "$OLD_FAIL" && -s "$OLD_FAIL" ]]; then
    if "$REAL_CC" -m68060 -m68881 -x assembler -c         "$OLD_FAIL" -o "$PREFLIGHT_DIR/old-minem68k.o"         >"$PREFLIGHT_DIR/old-minem68k.log" 2>&1; then
        say "  exact V0.5.18 MINEM68K failure replay: PASS"
    else
        say "FAIL: repaired assembler rejected the exact previous MINEM68K failure"
        cat "$PREFLIGHT_DIR/old-minem68k.log" | tee -a "$REPORT"
        exit 1
    fi
fi

say "  soft-float multilib: not required by Mini vMac 060 builds"

PLUS_OK=0
II16_OK=0
II256_OK=0

say ""
say "Startup phase 3/3: build all machine variants"

build_variant "PlusFull" "MacPlus" "MiniVMacPlusAmiga68k" && PLUS_OK=1 || true
build_variant "MacII16" "MacII16Color" "MiniVMacII16Amiga68k" && II16_OK=1 || true
build_variant "MacII256" "MacII256Color" "MiniVMacII256Amiga68k" && II256_OK=1 || true

say ""
say "============================================================"
say "V0.5.19 RESULTS"
say "CPU target      : 68060 + 68881"
say "Compiler        : $($REAL_CC --version | head -1)"
say "Assembler       : $AS_VERSION"
say "Profile         : -O2 -m68060 -m68881"
say "Mac Plus       : $([[ $PLUS_OK -eq 1 ]] && echo PASS || echo FAIL)"
say "Mac II 16-color: $([[ $II16_OK -eq 1 ]] && echo PASS || echo FAIL)"
say "Mac II 256     : $([[ $II256_OK -eq 1 ]] && echo PASS || echo FAIL)"
say ""
say "Expected output names:"
say "  $WORKROOT/bin/MiniVMacPlusAmiga68k.V0_5_19_060FPU_RTGFullscreen_MouseGrab_PauseGate_GAS239"
say "  $WORKROOT/bin/MiniVMacII16Amiga68k.V0_5_19_060FPU_RTGFullscreen_MouseGrab_PauseGate_GAS239"
say "  $WORKROOT/bin/MiniVMacII256Amiga68k.V0_5_19_060FPU_RTGFullscreen_MouseGrab_PauseGate_GAS239"
say ""
say "RTG launch modes:"
say "  <binary>                windowed RTG"
say "  <binary> --fullscreen   dedicated RTG fullscreen using current public RTG ModeID"
say "  <binary> --screenmode   ASL ScreenMode requester, then dedicated RTG fullscreen"
say ""
say "Host commands are chords only:"
say "  Ctrl+LAlt+F5        insert disk"
say "  Ctrl+LAlt+F6        eject disk"
say "  Ctrl+LAlt+F10       quit"
say "  Ctrl+LAlt+U         toggle windowed/fullscreen"
say "  Ctrl+LAlt+S         choose RTG screenmode + fullscreen"
say "  Ctrl+LAlt+G         grab/release mouse"
say "  Ctrl+LAlt+P         HARD host pause/resume (tick gate)"
say ""
say ""
say "Multiple-instance examples:"
say "  <binary> --instance MacA --instance-dir Work:MiniVMac/A"
say "  <binary> --instance MacB --instance-dir Work:MiniVMac/B"
say "Shared read-only example:"
say "  <binary> --instance Viewer2 --readonly-disks"
say ""
say "Report: $REPORT"

(( PLUS_OK + II16_OK + II256_OK > 0 )) || exit 1
