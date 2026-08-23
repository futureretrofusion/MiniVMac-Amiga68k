#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
# Future Retro Fusion - current GCC/NDK timeval compatibility.
# Changed: 2026-08-22.
from pathlib import Path
import sys
p=Path(sys.argv[1]); s=p.read_text(); marker='#define FRF_V0518_GCC6_HEADER_COMPAT 1'
if marker in s: raise SystemExit(0)
if 'gTimerRequest->tr_time.tv_secs' not in s or 'gTimerRequest->tr_time.tv_micro' not in s: raise SystemExit('V0.5.18 timeval anchors missing')
s=s.replace('    gTimerRequest->tr_time.tv_secs = us / 1000000UL;', '''#if defined(__GNUC__) && (__GNUC__ >= 6)\n    gTimerRequest->tr_time.tv_sec = us / 1000000UL;\n#else\n    gTimerRequest->tr_time.tv_secs = us / 1000000UL;\n#endif''',1)
s=s.replace('    gTimerRequest->tr_time.tv_micro = us % 1000000UL;', '''#if defined(__GNUC__) && (__GNUC__ >= 6)\n    gTimerRequest->tr_time.tv_usec = us % 1000000UL;\n#else\n    gTimerRequest->tr_time.tv_micro = us % 1000000UL;\n#endif''',1)
anchor='#define FRF_V058_HOST_PAUSE_GATE 1'
if anchor not in s: raise SystemExit('V0.5.8 pause marker missing')
s=s.replace(anchor,anchor+'\\n'+marker,1)
if 'tr_time.tv_sec = us / 1000000UL' not in s or 'tr_time.tv_usec = us % 1000000UL' not in s: raise SystemExit('current timeval fields missing')
p.write_text(s)
