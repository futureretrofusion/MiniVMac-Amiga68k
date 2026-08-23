# SPDX-License-Identifier: GPL-2.0-only
# Future Retro Fusion modifications/build tooling for Mini vMac.
# Changed: 2026-08-22.
# V0.5.10: move RTG ScreenMode host chord from Ctrl+LAlt+M to Ctrl+LAlt+S.

from pathlib import Path
import re
import sys

p = Path(sys.argv[1])
s = p.read_text()

if "FRF_V0510_SCREENMODE_HOTKEY_S" in s:
    raise SystemExit(0)

if "FRF_V058_HOST_PAUSE_GATE" not in s:
    raise SystemExit("V0.5.8 pause-gate baseline missing")

# Add marker next to latest host marker.
marker = "#define FRF_V058_HOST_PAUSE_GATE 1"
if marker not in s:
    raise SystemExit("V0.5.8 marker anchor missing")
s = s.replace(marker, marker + "\n#define FRF_V0510_SCREENMODE_HOTKEY_S 1", 1)

# Final runtime mapping. Amiga raw key codes:
# S = 0x21, M = 0x37.
patterns = [
    (
        r'if \(raw == 0x37\) \{ ChooseRTGModeAndFullscreen\(\); continue; \} /\* M \*/',
        'if (raw == 0x21) { ChooseRTGModeAndFullscreen(); continue; } /* S */'
    ),
    (
        r'if \(raw == 0x37\) \{ if \(down\) ChooseRTGModeAndFullscreen\(\); continue; \} /\* M \*/',
        'if (raw == 0x21) { if (down) ChooseRTGModeAndFullscreen(); continue; } /* S */'
    ),
]
changed = 0
for old, new in patterns:
    ns, n = re.subn(old, new, s, count=1)
    if n:
        s = ns
        changed += n

if changed == 0:
    raise SystemExit("final Ctrl+LAlt+M ScreenMode mapping not found")

# Update user-visible in-program usage text if present.
s = s.replace("Ctrl+LAlt+M   choose RTG screen mode + fullscreen",
              "Ctrl+LAlt+S   choose RTG screen mode + fullscreen")
s = s.replace("Ctrl+LAlt+M  choose RTG screen mode + fullscreen",
              "Ctrl+LAlt+S  choose RTG screen mode + fullscreen")
s = s.replace("Ctrl+LAlt+M         choose RTG screenmode + fullscreen",
              "Ctrl+LAlt+S         choose RTG screenmode + fullscreen")

# Safety: no host ScreenMode branch should remain on raw M.
if re.search(r'raw == 0x37[^\n]*ChooseRTGModeAndFullscreen', s):
    raise SystemExit("stale M ScreenMode host mapping remains")
if not re.search(r'raw == 0x21[^\n]*ChooseRTGModeAndFullscreen', s):
    raise SystemExit("S ScreenMode host mapping not installed")

p.write_text(s)
