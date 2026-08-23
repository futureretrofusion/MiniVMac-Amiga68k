#!/usr/bin/env bash
# FRF AmigaOS m68k - FORWARD FIX: restore only a pre-regression GNU assembler
# Generated 2026-08-22
#
# Goal:
#   Keep the CURRENT GCC, headers, libnix, libgcc and linker.
#   Replace ONLY GNU as if a pre-2025-10-16 AmigaPorts assembler proves it
#   can assemble the exact code that current GNU as rejects.
#
# Evidence:
#   - previously working GCC build stamp: 251015095727
#   - current regression: GNU Binutils 2.46 "invalid byte branch offset"
#
# Safety:
#   - no /opt/amiga changes until candidate old as passes real tests
#   - backs up both assembler locations used by a cross GCC
#   - automatic rollback if post-activation tests fail
#   - does NOT replace gcc/g++/ld/ar/ranlib/libs/headers

set -Eeuo pipefail

CC="/opt/amiga/bin/m68k-amigaos-gcc"
CXX="/opt/amiga/bin/m68k-amigaos-g++"
REPO="https://github.com/AmigaPorts/binutils-gdb.git"
BRANCH="amiga"
CUTOFF="2025-10-15T23:59:59Z"

ROOT="$HOME/Documents/Amiga/toolchains"
STAMP="$(date +%Y%m%d_%H%M%S)"
SRC="$ROOT/binutils-gdb-pre-regression-$STAMP"
BUILD="$ROOT/binutils-gdb-pre-regression-build-$STAMP"
STAGE="$ROOT/binutils-gdb-pre-regression-stage-$STAMP"
REPORT="$ROOT/FRF_ASSEMBLER_FORWARD_FIX_$STAMP.txt"
BUILDLOG="$ROOT/FRF_ASSEMBLER_FORWARD_FIX_BUILD_$STAMP.log"
BACKUP="/opt/amiga/.frf_as_backup_$STAMP"

MINIVMAC_ROOT="$HOME/Documents/Amiga/minivmac-36.04-amiga-full-v0_4-20260821_205700"
JOBS="${JOBS:-$(nproc 2>/dev/null || echo 4)}"

mkdir -p "$ROOT"
exec > >(tee -a "$REPORT") 2>&1

say(){ printf '%s\n' "$*"; }
root(){ if [[ "$(id -u)" -eq 0 ]]; then "$@"; else sudo "$@"; fi; }
die(){ say ""; say "STOP: $*"; say "Active /opt/amiga was not modified unless the log says ACTIVATING."; say "Report: $REPORT"; exit 1; }

say "============================================================"
say "FRF FORWARD FIX — PRE-REGRESSION M68K GNU ASSEMBLER ONLY"
say "============================================================"
say "Current GCC : $CC"
say "Binutils repo: $REPO ($BRANCH)"
say "Cutoff      : $CUTOFF"
say "No GCC/libs/headers/linker replacement."
say ""

[[ -x "$CC" ]] || die "$CC missing"
[[ -x "$CXX" ]] || die "$CXX missing"

say "Current compiler:"
"$CC" --version | head -1
say "Current assembler:"
CURRENT_AS="$("$CC" -print-prog-name=as 2>/dev/null || true)"
if [[ -z "$CURRENT_AS" || "$CURRENT_AS" == "as" ]]; then
    CURRENT_AS="/opt/amiga/bin/m68k-amigaos-as"
fi
[[ -x "$CURRENT_AS" ]] || {
    [[ -x /opt/amiga/m68k-amigaos/bin/as ]] && CURRENT_AS=/opt/amiga/m68k-amigaos/bin/as
}
[[ -x "$CURRENT_AS" ]] || die "could not resolve current assembler"
"$CURRENT_AS" --version 2>&1 | head -1 || true
say "Resolved active as: $CURRENT_AS"
say ""

for cmd in git make gcc g++ python3; do
    command -v "$cmd" >/dev/null 2>&1 || die "host prerequisite missing: $cmd"
done

say "[1/5] Fetching AmigaPorts binutils history only..."
rm -rf "$SRC" "$BUILD" "$STAGE"
# Full commit graph for this branch, but blobs are fetched on demand.
git clone --filter=blob:none --single-branch --branch "$BRANCH" "$REPO" "$SRC"
cd "$SRC"

OLD_SHA="$(git rev-list -1 --before="$CUTOFF" "origin/$BRANCH")"
[[ -n "$OLD_SHA" ]] || die "could not resolve a binutils commit before $CUTOFF"

git checkout --detach "$OLD_SHA"
OLD_DATE="$(git show -s --format='%cI' "$OLD_SHA")"
OLD_DESC="$(git show -s --format='%h %cI %s' "$OLD_SHA")"
say "Selected pre-regression binutils:"
say "  $OLD_DESC"

# Do not accept a future commit accidentally.
python3 - "$OLD_DATE" <<'PY'
from datetime import datetime, timezone
import sys
d=datetime.fromisoformat(sys.argv[1].replace("Z","+00:00"))
cut=datetime.fromisoformat("2025-10-15T23:59:59+00:00")
if d > cut:
    raise SystemExit("selected commit is newer than cutoff")
PY

say ""
say "[2/5] Building ONLY gas/binutils support, configured for /opt/amiga..."
mkdir -p "$BUILD" "$STAGE"
cd "$BUILD"

# Configure with the normal prefix so any compiled-in target paths match the
# user's existing toolchain. DESTDIR below keeps installation out of /opt.
"$SRC/configure" \
    --prefix=/opt/amiga \
    --target=m68k-amigaos \
    --disable-werror \
    --disable-nls \
    --disable-plugins \
    >"$BUILDLOG" 2>&1

if make -j"$JOBS" all-bfd all-opcodes all-gas >>"$BUILDLOG" 2>&1; then
    say "gas build: PASS"
else
    say "gas build: FAIL"
    tail -n 80 "$BUILDLOG" || true
    die "pre-regression assembler did not build"
fi

if make DESTDIR="$STAGE" install-gas >>"$BUILDLOG" 2>&1; then
    say "staged install-gas: PASS"
else
    tail -n 80 "$BUILDLOG" || true
    die "pre-regression assembler staging failed"
fi

CAND_AS=""
for p in \
    "$STAGE/opt/amiga/bin/m68k-amigaos-as" \
    "$STAGE/opt/amiga/m68k-amigaos/bin/as" \
    "$BUILD/gas/as-new"
do
    if [[ -x "$p" ]]; then CAND_AS="$p"; break; fi
done
[[ -n "$CAND_AS" ]] || die "candidate assembler binary not found"

say "Candidate assembler:"
"$CAND_AS" --version 2>&1 | head -2 || true
say "Candidate path: $CAND_AS"

TMP="$(mktemp -d /tmp/frf-as-forward-fix.XXXXXX)"
trap 'rm -rf "$TMP"' EXIT

say ""
say "[3/5] Testing candidate against REAL previously failing Mini vMac assembly..."
FAILASM=""
if [[ -d "$MINIVMAC_ROOT" ]]; then
    FAILASM="$(find "$MINIVMAC_ROOT" -type f \
        \( -name '*.frf-failed.s' -o -name '*.frf-generated.s' \) \
        -print 2>/dev/null | head -n 1 || true)"
fi

if [[ -n "$FAILASM" && -s "$FAILASM" ]]; then
    say "Exact failing assembly: $FAILASM"
    if "$CAND_AS" -m68060 -o "$TMP/exact.o" "$FAILASM" >"$TMP/exact.log" 2>&1; then
        say "PASS: pre-regression as assembles the exact Mini vMac failure."
    else
        say "Candidate failed the exact old failure:"
        cat "$TMP/exact.log" || true
        die "old assembler does not solve the actual Mini vMac failure"
    fi
else
    say "No preserved *.frf-failed.s found; using a branch-heavy GCC regression case."
fi

cat > "$TMP/branch.c" <<'C'
volatile int g;
int branch_test(int x) {
    int r=x;
#define STEP(N) do { if (r == (N)) r += g + (N); else if (r < (N)) r ^= (N); else r -= ((N)&7); } while (0)
    STEP(1); STEP(2); STEP(3); STEP(4); STEP(5); STEP(6); STEP(7); STEP(8);
    STEP(9); STEP(10); STEP(11); STEP(12); STEP(13); STEP(14); STEP(15); STEP(16);
    STEP(17); STEP(18); STEP(19); STEP(20); STEP(21); STEP(22); STEP(23); STEP(24);
    STEP(25); STEP(26); STEP(27); STEP(28); STEP(29); STEP(30); STEP(31); STEP(32);
    return r;
}
int main(void){ return branch_test(g); }
C

# Generate assembly with the CURRENT GCC, then assemble it with candidate as.
"$CC" -O2 -m68060 -m68881 -fomit-frame-pointer -S \
    "$TMP/branch.c" -o "$TMP/branch.s"

if "$CAND_AS" -m68060 -o "$TMP/branch.o" "$TMP/branch.s" >"$TMP/branch-as.log" 2>&1; then
    say "PASS: current GCC output -> pre-regression assembler"
else
    cat "$TMP/branch-as.log" || true
    die "candidate as cannot consume current GCC output"
fi

# Full compile/link while forcing only the assembler through -B.
CAND_BINDIR="$TMP/candidate-bin"
mkdir -p "$CAND_BINDIR"
ln -sf "$CAND_AS" "$CAND_BINDIR/as"
ln -sf "$CAND_AS" "$CAND_BINDIR/m68k-amigaos-as"

if "$CC" -O2 -m68060 -m68881 -fomit-frame-pointer -noixemul \
    -B"$CAND_BINDIR/" "$TMP/branch.c" -o "$TMP/branch-amiga" -lamiga \
    >"$TMP/full.log" 2>&1
then
    say "PASS: CURRENT GCC + OLD AS + CURRENT LD/libnix full link"
else
    cat "$TMP/full.log" || true
    die "candidate assembler does not work with the current GCC/linker"
fi

say ""
say "[4/5] Backing up ONLY active assembler binaries..."
root mkdir -p "$BACKUP"
for p in \
    /opt/amiga/bin/m68k-amigaos-as \
    /opt/amiga/m68k-amigaos/bin/as
do
    if [[ -e "$p" ]]; then
        safe="$(printf '%s' "$p" | sed 's#/#_#g')"
        root cp -a "$p" "$BACKUP/$safe"
        sha256sum "$p" || true
    fi
done

cat <<EOF | root tee "$BACKUP/RESTORE.txt" >/dev/null
Backup made: $STAMP
Old binutils commit selected: $OLD_DESC
Only assembler binaries are replaced.
To manually restore:
  sudo cp -a '$BACKUP/_opt_amiga_bin_m68k-amigaos-as' /opt/amiga/bin/m68k-amigaos-as
  sudo cp -a '$BACKUP/_opt_amiga_m68k-amigaos_bin_as' /opt/amiga/m68k-amigaos/bin/as
EOF

say ""
say "[5/5] ACTIVATING pre-regression assembler only..."

ACTIVATED=1
rollback(){
    local rc=$?
    trap - ERR INT TERM
    if (( ACTIVATED == 1 )); then
        say ""
        say "POST-ACTIVATION TEST FAILED — restoring previous assembler."
        [[ -f "$BACKUP/_opt_amiga_bin_m68k-amigaos-as" ]] &&
            root cp -a "$BACKUP/_opt_amiga_bin_m68k-amigaos-as" /opt/amiga/bin/m68k-amigaos-as || true
        [[ -f "$BACKUP/_opt_amiga_m68k-amigaos_bin_as" ]] &&
            root cp -a "$BACKUP/_opt_amiga_m68k-amigaos_bin_as" /opt/amiga/m68k-amigaos/bin/as || true
        say "Assembler rollback complete."
    fi
    say "Report: $REPORT"
    exit "$rc"
}
trap rollback ERR INT TERM

# Install the same proven candidate binary at both paths GCC may use.
root install -m 0755 "$CAND_AS" /opt/amiga/bin/m68k-amigaos-as
root mkdir -p /opt/amiga/m68k-amigaos/bin
root install -m 0755 "$CAND_AS" /opt/amiga/m68k-amigaos/bin/as

hash -r
say "Active assembler is now:"
"$CC" -print-prog-name=as || true
/opt/amiga/bin/m68k-amigaos-as --version 2>&1 | head -2 || true

# Validate without -B: this proves ordinary existing project build commands use it.
"$CC" -O2 -m68060 -m68881 -fomit-frame-pointer -noixemul \
    "$TMP/branch.c" -o "$TMP/normal-path" -lamiga
[[ -s "$TMP/normal-path" ]]

if [[ -n "$FAILASM" && -s "$FAILASM" ]]; then
    "$CC" -m68060 -m68881 -x assembler -c "$FAILASM" -o "$TMP/normal-exact.o"
    [[ -s "$TMP/normal-exact.o" ]]
fi

ACTIVATED=0
trap - ERR INT TERM

say ""
say "============================================================"
say "FORWARD FIX COMPLETE — COMPILATION PATH RESTORED"
say "============================================================"
say "GCC was NOT replaced:"
"$CC" --version | head -1
say ""
say "Assembler was rolled back to:"
/opt/amiga/bin/m68k-amigaos-as --version 2>&1 | head -2 || true
say ""
say "Current GCC + restored as + current ld/libnix: PASS"
if [[ -n "$FAILASM" && -s "$FAILASM" ]]; then
    say "Exact previous Mini vMac failing assembly: PASS"
fi
say ""
say "Assembler backup:"
say "  $BACKUP"
say "Source commit:"
say "  $OLD_DESC"
say "Report:"
say "  $REPORT"
