#!/usr/bin/env bash
set -Eeuo pipefail

CC="${CC68K:-/opt/amiga/bin/m68k-amigaos-gcc}"
EXPECTED_AS_VERSION="2.39.0.241223-114644"

echo "=== Mini vMac V0.5.19 toolchain gate ==="
"$CC" --version | head -1

AS="$("$CC" -print-prog-name=as 2>/dev/null || true)"
if [[ -z "$AS" || "$AS" == "as" ]]; then
    AS="/opt/amiga/m68k-amigaos/bin/as"
fi
[[ -x "$AS" ]] || { echo "FAIL: assembler missing: $AS"; exit 1; }

ASVER="$("$AS" --version 2>&1 | head -1)"
echo "$ASVER"
[[ "$ASVER" == *"$EXPECTED_AS_VERSION"* ]] || {
    echo "FAIL: expected verified GNU as $EXPECTED_AS_VERSION"
    exit 1
}
echo "Assembler generation: PASS"

TD="$(mktemp -d /tmp/minivmac-v0519-audit.XXXXXX)"
trap 'rm -rf "$TD"' EXIT

cat > "$TD/hard.c" <<'C'
volatile double a=1.25,b=3.5;
int main(void){ volatile double x=a*b+a; return x>0.0?0:1; }
C
"$CC" -O2 -m68060 -m68881 -noixemul "$TD/hard.c" -o "$TD/hard" -lamiga
echo "68060 + 68881 + libnix: PASS"

python3 - "$TD/branches.c" <<'PY'
import sys
with open(sys.argv[1],"w") as f:
    f.write("volatile int g;\nint f(int x){\n")
    for i in range(1600):
        f.write(f"if(x=={i})x+=g+{i};else if(x<{i})x^={i};else x-={i&7};\n")
    f.write("return x;}\nint main(void){return f(g);}\n")
PY
"$CC" -O2 -m68060 -m68881 -noixemul "$TD/branches.c" -o "$TD/branches" -lamiga
echo "Branch-heavy GCC -> GAS -> link: PASS"
echo "=== READY FOR V0.5.19 ==="
