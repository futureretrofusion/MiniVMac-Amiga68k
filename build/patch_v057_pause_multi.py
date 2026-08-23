# SPDX-License-Identifier: GPL-2.0-only
# Future Retro Fusion modifications/build tooling for Mini vMac.
# Changed: 2026-08-22.
# This file is distributed under GNU GPL version 2 only.

from pathlib import Path
import sys

p = Path(sys.argv[1])
s = p.read_text()

if 'FRF_V057_PAUSE_MULTI_INSTANCE' in s:
    raise SystemExit(0)

if 'FRF_V056_MOUSE_GRAB' not in s:
    raise SystemExit('V0.5.6 mouse-grab baseline missing')

# -------------------------------------------------------------------------
# Marker + per-process runtime configuration.
# -------------------------------------------------------------------------
marker = '#define FRF_V056_MOUSE_GRAB 1'
s = s.replace(marker, marker + '\n#define FRF_V057_PAUSE_MULTI_INSTANCE 1', 1)

anchor = 'static int gDiskArgCount = 0;\n'
if anchor not in s:
    raise SystemExit('disk-argument globals anchor missing')
s = s.replace(anchor, anchor + r'''

/* V0.5.7 multi-instance host configuration. All state is per process. */
static char *gInstanceName = NULL;
static char *gInstanceDiskDir = NULL;
static int gForceReadOnlyDisks = 0;
static char gHostWindowTitle[192];

static void UpdateHostWindowTitle(void);
static void ToggleSystemPause(void);
''', 1)

# -------------------------------------------------------------------------
# Help text.
# -------------------------------------------------------------------------
help_anchor = '        "  --nosound         suppress host sound output\\n"\n'
if help_anchor not in s:
    raise SystemExit('--nosound help anchor missing')
s = s.replace(help_anchor, help_anchor +
'''        "  --instance NAME   label this emulator instance/window\\n"\n'''
'''        "  --instance-dir P  use P/disk0.dsk, P/disk1.dsk, ...\\n"\n'''
'''        "  --disk-dir P      alias for --instance-dir\\n"\n'''
'''        "  --readonly-disks  force disk images read-only (safe sharing)\\n"\n'''
'''        "  --paused          start with Macintosh CPU paused\\n"\n''', 1)

hot_anchor = '        "  Ctrl+LAlt+G   grab/release mouse\\n",'
if hot_anchor not in s:
    raise SystemExit('mouse chord help anchor missing')
s = s.replace(hot_anchor,
'''        "  Ctrl+LAlt+G   grab/release mouse\\n"\n'''
'''        "  Ctrl+LAlt+P   pause/resume Macintosh system\\n",''', 1)

# -------------------------------------------------------------------------
# Command-line options. Insert before --rom to preserve all existing options.
# -------------------------------------------------------------------------
parse_anchor = '''        } else if (0 == strcmp(a, "--rom") || 0 == strcmp(a, "-r")) {
'''
if parse_anchor not in s:
    raise SystemExit('--rom parser anchor missing')
parse = r'''        } else if (0 == strcmp(a, "--instance")) {
            if (++i >= gArgc) {
                fprintf(stderr, "%s: --instance needs a name\n", AMIGA_PORT_TAG);
                return falseblnr;
            }
            gInstanceName = gArgv[i];
        } else if (0 == strncmp(a, "--instance=", 11)) {
            gInstanceName = a + 11;
        } else if (0 == strcmp(a, "--instance-dir") ||
                   0 == strcmp(a, "--disk-dir")) {
            if (++i >= gArgc) {
                fprintf(stderr, "%s: --instance-dir/--disk-dir needs a path\n",
                    AMIGA_PORT_TAG);
                return falseblnr;
            }
            gInstanceDiskDir = gArgv[i];
        } else if (0 == strncmp(a, "--instance-dir=", 15)) {
            gInstanceDiskDir = a + 15;
        } else if (0 == strncmp(a, "--disk-dir=", 11)) {
            gInstanceDiskDir = a + 11;
        } else if (0 == strcmp(a, "--readonly-disks")) {
            gForceReadOnlyDisks = 1;
        } else if (0 == strcmp(a, "--paused")) {
            SpeedStopped = trueblnr;
'''
s = s.replace(parse_anchor, parse + parse_anchor, 1)

# -------------------------------------------------------------------------
# Per-instance disk-drawer path helpers.
# -------------------------------------------------------------------------
load_sig = 'static blnr LoadInitialImages(void)'
load_pos = s.find(load_sig)
if load_pos < 0:
    raise SystemExit('LoadInitialImages missing')

if 'FRF57JoinDrawerPath' not in s:
    helper = r'''static blnr FRF57JoinDrawerPath(char *dst, size_t cap,
    const char *drawer, const char *leaf)
{
    size_t dn, ln;
    int addSep;

    if (dst == NULL || cap == 0 || drawer == NULL || leaf == NULL)
        return falseblnr;

    dn = strlen(drawer);
    ln = strlen(leaf);
    addSep = (dn != 0 && drawer[dn - 1] != ':' && drawer[dn - 1] != '/') ? 1 : 0;

    if (dn + (size_t)addSep + ln + 1 > cap)
        return falseblnr;

    memcpy(dst, drawer, dn);
    if (addSep) dst[dn++] = '/';
    memcpy(dst + dn, leaf, ln + 1);
    return trueblnr;
}

static blnr FRF57BuildNumberedDiskPath(char *dst, size_t cap,
    const char *drawer, unsigned slot)
{
    char leaf[32];
    char digits[12];
    unsigned n = slot;
    unsigned nd = 0;
    unsigned j;
    size_t pos = 0;

    memcpy(leaf, "disk", 4);
    pos = 4;
    do {
        digits[nd++] = (char)('0' + (n % 10));
        n /= 10;
    } while (n != 0 && nd < sizeof(digits));

    for (j = 0; j < nd; ++j)
        leaf[pos++] = digits[nd - 1 - j];
    memcpy(leaf + pos, ".dsk", 5);

    return FRF57JoinDrawerPath(dst, cap, drawer, leaf);
}

'''
    s = s[:load_pos] + helper + s[load_pos:]
    load_pos += len(helper)

# Insert an early isolated-drawer branch at the top of LoadInitialImages.
b = s.find('{', load_pos)
if b < 0:
    raise SystemExit('LoadInitialImages opening brace missing')

exact_slots = 'Sony_InsertExactDisk0Slot' in s
insert_call = ('Sony_InsertExactDisk0Slot(instancePath, (tDrive)slot, falseblnr)'
               if exact_slots else 'Sony_Insert1(instancePath, falseblnr)')
load_branch = r'''
    /*
     * V0.5.7: when an instance drawer is supplied, automatic numbered-disk
     * discovery is isolated to that drawer. Explicit --disk arguments still
     * take precedence and retain their existing deterministic behavior.
     */
    if (gDiskArgCount == 0 && gInstanceDiskDir != NULL &&
        gInstanceDiskDir[0] != 0)
    {
        int slot;
        char instancePath[512];
        FILE *probe;

        fprintf(stderr, "%s: instance disk drawer: %s\n",
            AMIGA_PORT_TAG, gInstanceDiskDir);

        for (slot = 0; slot < (int)NumDrives; ++slot) {
            if (!FRF57BuildNumberedDiskPath(instancePath,
                    sizeof(instancePath), gInstanceDiskDir,
                    (unsigned)slot))
            {
                fprintf(stderr, "%s: instance disk path too long\n",
                    AMIGA_PORT_TAG);
                return falseblnr;
            }

            probe = fopen(instancePath, "rb");
            if (probe == NULL) {
                fprintf(stderr,
                    "%s: instance scan stopped at missing slot %d: %s\n",
                    AMIGA_PORT_TAG, slot, instancePath);
                break;
            }
            fclose(probe);

            fprintf(stderr, "%s: instance slot %d <- %s\n",
                AMIGA_PORT_TAG, slot, instancePath);

            if (!INSERT_CALL)
                return falseblnr;
        }

        return trueblnr;
    }
'''.replace('INSERT_CALL', insert_call)
s = s[:b+1] + load_branch + s[b+1:]

# -------------------------------------------------------------------------
# Force read-only opening when requested. Patch only known disk insert funcs.
# -------------------------------------------------------------------------
def function_span(text, signature):
    a = text.find(signature)
    if a < 0:
        return None
    b = text.find('{', a)
    if b < 0:
        return None
    depth = 0
    state = 'code'
    i = b
    while i < len(text):
        ch = text[i]
        nx = text[i+1] if i+1 < len(text) else ''
        if state == 'code':
            if ch == '/' and nx == '/':
                state = 'line'; i += 2; continue
            if ch == '/' and nx == '*':
                state = 'block'; i += 2; continue
            if ch == '"':
                state = 'str'; i += 1; continue
            if ch == "'":
                state = 'chr'; i += 1; continue
            if ch == '{': depth += 1
            elif ch == '}':
                depth -= 1
                if depth == 0:
                    return a, i + 1
            i += 1
        elif state == 'line':
            if ch == '\n': state = 'code'
            i += 1
        elif state == 'block':
            if ch == '*' and nx == '/': state = 'code'; i += 2
            else: i += 1
        else:
            q = '"' if state == 'str' else "'"
            if ch == '\\': i += 2
            elif ch == q: state = 'code'; i += 1
            else: i += 1
    return None

for sig in [
    'static blnr Sony_InsertExactDisk0Slot(char *path, tDrive d, blnr silentfail)',
    'static blnr Sony_Insert1(char *path, blnr silentfail)'
]:
    span = function_span(s, sig)
    if span is None:
        continue
    a, e = span
    f = s[a:e]
    needle = 'f = fopen(path, "rb+");'
    if needle in f:
        f = f.replace(needle,
            'f = gForceReadOnlyDisks ? NULL : fopen(path, "rb+");', 1)
        s = s[:a] + f + s[e:]

# -------------------------------------------------------------------------
# Make newly-created default disks use the instance drawer too.
# -------------------------------------------------------------------------
span = function_span(s, 'static void MakeNewDiskAtDefault(ui5b L)')
if span is not None:
    a, e = span
    old_func = s[a:e]
    new_func = r'''static void MakeNewDiskAtDefault(ui5b L)
{
    int i;
    char leaf[64];
    char path[512];
    FILE *probe;

    for (i = 1; i < 1000; ++i) {
        if (i == 1) strcpy(leaf, "untitled.dsk");
        else sprintf(leaf, "untitled%d.dsk", i);

        if (gInstanceDiskDir != NULL && gInstanceDiskDir[0] != 0) {
            if (!FRF57JoinDrawerPath(path, sizeof(path),
                    gInstanceDiskDir, leaf))
            {
                MacMsg(kStrOpenFailTitle, kStrOpenFailMessage, falseblnr);
                return;
            }
        } else {
            strcpy(path, leaf);
        }

        probe = fopen(path, "rb");
        if (probe == NULL) { MakeNewDisk(L, path); return; }
        fclose(probe);
    }
    MacMsg(kStrOpenFailTitle, kStrOpenFailMessage, falseblnr);
}'''
    s = s[:a] + new_func + s[e:]

# -------------------------------------------------------------------------
# Window title and stock Mini vMac SpeedStopped pause control.
# -------------------------------------------------------------------------
chord_anchor = '''static blnr HostCommandChord(UWORD qual)
{
'''
if chord_anchor not in s:
    raise SystemExit('HostCommandChord anchor missing')

runtime_helpers = r'''static void UpdateHostWindowTitle(void)
{
    const char *name = gInstanceName;

    if (name != NULL && name[0] != 0) {
        if (SpeedStopped)
            sprintf(gHostWindowTitle, "Mini vMac [%s] [PAUSED]", name);
        else
            sprintf(gHostWindowTitle, "Mini vMac [%s]", name);
    } else {
        if (SpeedStopped)
            strcpy(gHostWindowTitle, "Mini vMac [PAUSED]");
        else
            strcpy(gHostWindowTitle, "Mini vMac - AmigaOS 68k");
    }

    if (gWin != NULL)
        SetWindowTitles(gWin, gHostWindowTitle, (STRPTR)-1);
}

static void ToggleSystemPause(void)
{
    SpeedStopped = !SpeedStopped;

    /* Never leave guest modifiers/buttons or a host mouse grab latched. */
    DisconnectKeyCodes(0);
    MyMouseButtonSet(falseblnr);
    if (SpeedStopped && gMouseGrabbed)
        SetMouseGrabbed(0, "system paused");

    NeedWholeScreenDraw = trueblnr;
    UpdateHostWindowTitle();

    fprintf(stderr, "%s: system %s%s%s\n",
        AMIGA_PORT_TAG,
        SpeedStopped ? "PAUSED" : "RESUMED",
        (gInstanceName != NULL && gInstanceName[0] != 0) ? " instance=" : "",
        (gInstanceName != NULL && gInstanceName[0] != 0) ? gInstanceName : "");
}

'''
s = s.replace(chord_anchor, runtime_helpers + chord_anchor, 1)

# Ensure every newly opened host window picks up instance/pause title.
mouse_open = '''static void MouseHostWindowOpened(void)
{
    gPointerHidden = 0;
'''
if mouse_open not in s:
    raise SystemExit('MouseHostWindowOpened anchor missing')
s = s.replace(mouse_open,
'''static void MouseHostWindowOpened(void)
{
    gPointerHidden = 0;
    UpdateHostWindowTitle();
''', 1)

# Add Ctrl+LAlt+P. Also swallow both key-down and key-up for recognized host
# command keys so guest applications do not see an unmatched key-up event.
old_keys = '''            if (down && HostCommandChord(qual)) {
                if (raw == 0x54) { RequestDiskImage(); continue; } /* F5 */
                if (raw == 0x55) { EjectLastHostDisk(); continue; } /* F6 */
                if (raw == 0x59) { ForceMacOff = trueblnr; continue; } /* F10 */
                if (raw == 0x16) { ToggleRTGFullscreen(); continue; } /* U */
                if (raw == 0x37) { ChooseRTGModeAndFullscreen(); continue; } /* M */
                if (raw == 0x24) { ToggleMouseGrab(); continue; } /* G */
            }
'''
new_keys = '''            if (HostCommandChord(qual)) {
                if (raw == 0x54) { if (down) RequestDiskImage(); continue; } /* F5 */
                if (raw == 0x55) { if (down) EjectLastHostDisk(); continue; } /* F6 */
                if (raw == 0x59) { if (down) ForceMacOff = trueblnr; continue; } /* F10 */
                if (raw == 0x16) { if (down) ToggleRTGFullscreen(); continue; } /* U */
                if (raw == 0x37) { if (down) ChooseRTGModeAndFullscreen(); continue; } /* M */
                if (raw == 0x24) { if (down) ToggleMouseGrab(); continue; } /* G */
                if (raw == 0x19) { if (down) ToggleSystemPause(); continue; } /* P */
            }
'''
if old_keys not in s:
    raise SystemExit('V0.5.6 host key block missing')
s = s.replace(old_keys, new_keys, 1)

# -------------------------------------------------------------------------
# Start-up diagnostics intentionally do not patch main().
#
# V0.5.7 originally required an exact adjacency between ScanCommandLine()
# and InitOSGLU(). V0.4.2+ Amiga trees may insert valid diagnostics or boot
# setup between those calls. Instance identity is already visible in the
# window title and instance-disk logs, so main() is left untouched.
# -------------------------------------------------------------------------

p.write_text(s)
