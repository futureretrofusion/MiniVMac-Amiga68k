#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
set -Eeuo pipefail

SCRIPT_DIR="$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)"
CC="${CC68K:-/opt/amiga/bin/m68k-amigaos-gcc}"
AR="${AR68K:-/opt/amiga/bin/m68k-amigaos-ar}"
RANLIB="${RANLIB68K:-/opt/amiga/bin/m68k-amigaos-ranlib}"

EXPECTED_AS="2.39.0.241223-114644"
HFS_REPO="https://github.com/Distrotech/hfsutils.git"
HFS_COMMIT="f8525637d55fddcf9a457d1ee433c3fd39c7d59c"

ROOT="${1:-$HOME/Documents/Amiga/MiniVMacShared_V0_5_20}"
HFS="$ROOT/hfsutils"
OUT="$ROOT/bin"
LOG="$ROOT/V0_5_20_SHARED_HFS_BUILD.log"
JOBS="${JOBS:-2}"

mkdir -p "$ROOT" "$OUT"
: > "$LOG"

say() { echo "$*" | tee -a "$LOG"; }
die() { say "FAIL: $*"; exit 1; }

say "============================================================"
say "Mini vMac V0.5.20 Shared HFS Folder Bridge"
say "============================================================"
say "Project: $ROOT"
say "The active /opt/amiga toolchain will NOT be modified."

for x in git python3 make; do
    command -v "$x" >/dev/null 2>&1 ||
        die "missing host tool: $x"
done

[[ -x "$CC" ]] || die "missing compiler: $CC"
[[ -x "$AR" ]] || die "missing archiver: $AR"
[[ -x "$RANLIB" ]] || die "missing ranlib: $RANLIB"

GCCVER="$("$CC" --version | head -1)"
AS="$("$CC" -print-prog-name=as)"
[[ -x "$AS" ]] || die "GCC-resolved assembler missing"
ASVER="$("$AS" --version 2>&1 | head -1)"

say "Compiler : $GCCVER"
say "Assembler: $ASVER"

[[ "$ASVER" == *"$EXPECTED_AS"* ]] ||
    die "verified GNU as 2.39 baseline is not active"

TD="$(mktemp -d /tmp/minivmac-share-preflight.XXXXXX)"
trap 'rm -rf "$TD"' EXIT

cat > "$TD/a.c" <<'EOF'
volatile double a=1.25,b=2.0;
int main(void){ return (a*b)>0.0 ? 0 : 1; }
EOF

"$CC" -O2 -m68060 -m68881 -noixemul \
    "$TD/a.c" -o "$TD/a" -lamiga \
    >>"$LOG" 2>&1 ||
    die "68060 compile/link preflight"

say "Toolchain preflight: PASS"

if [[ -d "$HFS/.git" ]]; then
    GOT="$(git -C "$HFS" rev-parse HEAD)"
    [[ "$GOT" == "$HFS_COMMIT" ]] ||
        die "existing hfsutils checkout is not pinned revision"
else
    rm -rf "$HFS"
    git clone "$HFS_REPO" "$HFS" >>"$LOG" 2>&1 ||
        die "hfsutils clone"
    git -C "$HFS" checkout --detach "$HFS_COMMIT" \
        >>"$LOG" 2>&1 ||
        die "hfsutils checkout"
fi

say "hfsutils: $(git -C "$HFS" rev-parse HEAD)"

python3 "$SCRIPT_DIR/tools/patch_hfsutils_amiga.py" \
    "$HFS/libhfs/os/unix.c" | tee -a "$LOG"

cd "$HFS/libhfs"
rm -f config.cache

CC="$CC" \
RANLIB="$RANLIB" \
CFLAGS="-O2 -m68060 -m68881 -fomit-frame-pointer -noixemul" \
./configure --host=m68k-amigaos >>"$LOG" 2>&1 || {
    tail -n 120 "$LOG"
    die "libhfs configure"
}

make clean >>"$LOG" 2>&1 || true

make -j"$JOBS" \
    CC="$CC" \
    AR="$AR rc" \
    RANLIB="$RANLIB" \
    COPTS="-O2 -m68060 -m68881 -fomit-frame-pointer -noixemul" \
    >>"$LOG" 2>&1 || {
    tail -n 160 "$LOG"
    die "libhfs cross build"
}

LIB="$HFS/libhfs/libhfs_utils.a"
[[ -s "$LIB" ]] || die "libhfs_utils.a missing"
say "libhfs cross build: PASS"

"$CC" \
    -std=gnu99 \
    -O2 -m68060 -m68881 \
    -fomit-frame-pointer -fno-strict-aliasing \
    -noixemul \
    -I"$HFS/libhfs" \
    "$SCRIPT_DIR/src/MiniVMacShared.c" \
    "$LIB" -lamiga \
    -o "$OUT/MiniVMacShared" \
    >>"$LOG" 2>&1 || {
    tail -n 180 "$LOG"
    die "MiniVMacShared compile/link"
}

[[ -s "$OUT/MiniVMacShared" ]] ||
    die "MiniVMacShared output missing"

say ""
say "PASS: $OUT/MiniVMacShared"
ls -lh "$OUT/MiniVMacShared" | tee -a "$LOG"
sha256sum "$OUT/MiniVMacShared" | tee -a "$LOG"

say ""
say "Example on Amiga:"
say "MiniVMacShared --emulator PROGDIR:MiniVMacII256Amiga68k.V0_5_19_060FPU_RTGFullscreen_MouseGrab_PauseGate_GAS239 \\"
say "  --shared Work:MiniVMac/Shared --shared-name AMIGA -- --screenmode"
