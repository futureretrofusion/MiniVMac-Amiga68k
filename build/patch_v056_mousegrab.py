# SPDX-License-Identifier: GPL-2.0-only
# Future Retro Fusion modifications/build tooling for Mini vMac.
# Changed: 2026-08-22.
# This file is distributed under GNU GPL version 2 only.

from pathlib import Path
import sys

p = Path(sys.argv[1])
s = p.read_text()

if 'FRF_V056_MOUSE_GRAB' in s:
    raise SystemExit(0)

marker = '#define FRF_V054_RTG_FULLSCREEN_SELECTOR 1'
if marker not in s:
    raise SystemExit('V0.5.4 RTG fullscreen baseline missing')
s = s.replace(marker, marker + '\n#define FRF_V056_MOUSE_GRAB 1', 1)

anchor = 'static int gRequestRTGModeAtStart = 0;\n'
if anchor not in s:
    raise SystemExit('RTG global anchor missing')
s = s.replace(anchor, anchor + '''
static int gMouseGrabbed = 0;
static LONG gGrabGuestX = 0;
static LONG gGrabGuestY = 0;
static UWORD *gBlankPointer = NULL;
static int gPointerHidden = 0;

static void MouseHostWindowOpened(void);
static void MouseHostWindowClosing(void);
static void ToggleMouseGrab(void);
''', 1)

old = '''        "Host chords (plain keys go to Macintosh):\\n"\n        "  Ctrl+LAlt+F5   insert image\\n"\n        "  Ctrl+LAlt+F6   eject last image\\n"\n        "  Ctrl+LAlt+F10  quit\\n"\n        "  Ctrl+LAlt+F/F11 toggle RTG window/fullscreen\\n"\n        "  Ctrl+LAlt+M/F12 choose RTG screen mode + fullscreen\\n",'''
new = '''        "Host chords (plain keys go to Macintosh):\\n"\n        "  Ctrl+LAlt+F5  insert image\\n"\n        "  Ctrl+LAlt+F6  eject last image\\n"\n        "  Ctrl+LAlt+F10 quit\\n"\n        "  Ctrl+LAlt+U   toggle RTG window/fullscreen\\n"\n        "  Ctrl+LAlt+M   choose RTG screen mode + fullscreen\\n"\n        "  Ctrl+LAlt+G   grab/release mouse\\n",'''
if old not in s:
    raise SystemExit('V0.5.4 host chord help anchor missing')
s = s.replace(old, new, 1)

old = '''static void CloseRTGSurface(void)
{
    gVideoReady = 0;
    if (gWin != NULL) { CloseWindow(gWin); gWin = NULL; }
'''
new = '''static void CloseRTGSurface(void)
{
    gVideoReady = 0;
    if (gWin != NULL) {
        MouseHostWindowClosing();
        CloseWindow(gWin);
        gWin = NULL;
    }
'''
if old not in s:
    raise SystemExit('CloseRTGSurface anchor missing')
s = s.replace(old, new, 1)

old = '''    if (gWin == NULL) {
        if (gRTGScreen != NULL) { CloseScreen(gRTGScreen); gRTGScreen=NULL; }
        return falseblnr;
    }

    isCyber = GetCyberMapAttr(gWin->RPort->BitMap, CYBRMATTR_ISCYBERGFX);
'''
new = '''    if (gWin == NULL) {
        if (gRTGScreen != NULL) { CloseScreen(gRTGScreen); gRTGScreen=NULL; }
        return falseblnr;
    }

    MouseHostWindowOpened();

    isCyber = GetCyberMapAttr(gWin->RPort->BitMap, CYBRMATTR_ISCYBERGFX);
'''
if old not in s:
    raise SystemExit('OpenRTGSurface ready anchor missing')
s = s.replace(old, new, 1)

old = '''    if (gWin == NULL) {
        CloseScreen(gNativeScreen); gNativeScreen = NULL;
        return falseblnr;
    }
    SetRast(gWin->RPort, 8);
'''
new = '''    if (gWin == NULL) {
        CloseScreen(gNativeScreen); gNativeScreen = NULL;
        return falseblnr;
    }
    MouseHostWindowOpened();
    SetRast(gWin->RPort, 8);
'''
if old in s:
    s = s.replace(old, new, 1)

old = '''    else {
        if (gWin != NULL) { CloseWindow(gWin); gWin = NULL; }
        if (gRGB24 != NULL) { FreeVec(gRGB24); gRGB24 = NULL; gRGB24Bytes = 0; }
    }
    if (gNativeScreen != NULL) { CloseScreen(gNativeScreen); gNativeScreen = NULL; }
    if (gRTGScreen != NULL) { CloseScreen(gRTGScreen); gRTGScreen = NULL; }
    if (CyberGfxBase != NULL) { CloseLibrary(CyberGfxBase); CyberGfxBase = NULL; }
'''
new = '''    else {
        if (gWin != NULL) { MouseHostWindowClosing(); CloseWindow(gWin); gWin = NULL; }
        if (gRGB24 != NULL) { FreeVec(gRGB24); gRGB24 = NULL; gRGB24Bytes = 0; }
    }
    if (gNativeScreen != NULL) { CloseScreen(gNativeScreen); gNativeScreen = NULL; }
    if (gRTGScreen != NULL) { CloseScreen(gRTGScreen); gRTGScreen = NULL; }
    if (gBlankPointer != NULL) { FreeVec(gBlankPointer); gBlankPointer = NULL; }
    gPointerHidden = 0;
    if (CyberGfxBase != NULL) { CloseLibrary(CyberGfxBase); CyberGfxBase = NULL; }
'''
if old not in s:
    raise SystemExit('Screen_UnInit cleanup anchor missing')
s = s.replace(old, new, 1)

anchor = '''static blnr HostCommandChord(UWORD qual)
{
'''
if anchor not in s:
    raise SystemExit('HostCommandChord anchor missing')
helpers = r'''static ULONG VMacIDCMPMask(void)
{
    ULONG flags = IDCMP_RAWKEY | IDCMP_MOUSEBUTTONS | IDCMP_MOUSEMOVE |
                  IDCMP_ACTIVEWINDOW | IDCMP_INACTIVEWINDOW;
    if (gVideoMode == AMIGA_VIDEO_RTG && !gFullscreen)
        flags |= IDCMP_CLOSEWINDOW;
    if (gMouseGrabbed)
        flags |= IDCMP_DELTAMOVE;
    return flags;
}

static void EnsureBlankPointer(void)
{
    if (gBlankPointer == NULL) {
        gBlankPointer = (UWORD *)AllocVec(6UL * sizeof(UWORD),
            MEMF_CHIP | MEMF_CLEAR);
    }
}

static void SetVMacPointerHidden(int hide)
{
    if (gWin == NULL) return;
    if (hide) {
        EnsureBlankPointer();
        if (gBlankPointer != NULL && !gPointerHidden) {
            SetPointer(gWin, gBlankPointer, 1, 16, 0, 0);
            gPointerHidden = 1;
        }
    } else if (gPointerHidden) {
        ClearPointer(gWin);
        gPointerHidden = 0;
    }
}

static int MouseInsideVMacClient(LONG mx, LONG my)
{
    LONG left, top, right, bottom;
    if (gWin == NULL) return 0;

    if (gFullscreen || gVideoMode == AMIGA_VIDEO_NATIVE16) {
        left = 0; top = 0;
        right = (LONG)gWin->Width;
        bottom = (LONG)gWin->Height;
    } else {
        left = (LONG)gWin->BorderLeft;
        top = (LONG)gWin->BorderTop;
        right = (LONG)gWin->Width - (LONG)gWin->BorderRight;
        bottom = (LONG)gWin->Height - (LONG)gWin->BorderBottom;
    }
    return mx >= left && mx < right && my >= top && my < bottom;
}

static void UpdateVMacPointerVisibility(LONG mx, LONG my)
{
    if (gMouseGrabbed) SetVMacPointerHidden(1);
    else SetVMacPointerHidden(MouseInsideVMacClient(mx, my));
}

static void ApplyMouseGrabIDCMP(void)
{
    if (gWin == NULL) return;
    (void)ModifyIDCMP(gWin, VMacIDCMPMask());
    gWin->Flags |= WFLG_REPORTMOUSE;
}

static void SetMouseGrabbed(int grabbed, const char *reason)
{
    gMouseGrabbed = grabbed ? 1 : 0;
    if (gMouseGrabbed) {
        gGrabGuestX = (LONG)CurMouseH;
        gGrabGuestY = (LONG)CurMouseV;
    }
    ApplyMouseGrabIDCMP();
    if (gWin != NULL) {
        if (gMouseGrabbed) SetVMacPointerHidden(1);
        else UpdateVMacPointerVisibility((LONG)gWin->MouseX,
                                         (LONG)gWin->MouseY);
    }
    if (reason != NULL)
        fprintf(stderr, "%s: mouse %s (%s)\n", AMIGA_PORT_TAG,
            gMouseGrabbed ? "GRABBED" : "RELEASED", reason);
    else
        fprintf(stderr, "%s: mouse %s\n", AMIGA_PORT_TAG,
            gMouseGrabbed ? "GRABBED" : "RELEASED");
}

static void ToggleMouseGrab(void)
{
    SetMouseGrabbed(!gMouseGrabbed, "Ctrl+LAlt+G");
}

static void MouseHostWindowOpened(void)
{
    gPointerHidden = 0;
    ApplyMouseGrabIDCMP();
    if (gWin != NULL) {
        if (gMouseGrabbed) SetVMacPointerHidden(1);
        else UpdateVMacPointerVisibility((LONG)gWin->MouseX,
                                         (LONG)gWin->MouseY);
    }
}

static void MouseHostWindowClosing(void)
{
    if (gWin != NULL && gPointerHidden) ClearPointer(gWin);
    gPointerHidden = 0;
}

'''
s = s.replace(anchor, helpers + anchor, 1)

old = '''            if (down && HostCommandChord(qual)) {
                if (raw == 0x54) { RequestDiskImage(); continue; } /* F5 */
                if (raw == 0x55) { EjectLastHostDisk(); continue; } /* F6 */
                if (raw == 0x59) { ForceMacOff = trueblnr; continue; } /* F10 */
                if (raw == 0x23 || raw == 0x4B) { ToggleRTGFullscreen(); continue; } /* F / F11 */
                if (raw == 0x37 || raw == 0x6F) { ChooseRTGModeAndFullscreen(); continue; } /* M / F12 */
            }
'''
new = '''            if (down && HostCommandChord(qual)) {
                if (raw == 0x54) { RequestDiskImage(); continue; } /* F5 */
                if (raw == 0x55) { EjectLastHostDisk(); continue; } /* F6 */
                if (raw == 0x59) { ForceMacOff = trueblnr; continue; } /* F10 */
                if (raw == 0x16) { ToggleRTGFullscreen(); continue; } /* U */
                if (raw == 0x37) { ChooseRTGModeAndFullscreen(); continue; } /* M */
                if (raw == 0x24) { ToggleMouseGrab(); continue; } /* G */
            }
'''
if old not in s:
    raise SystemExit('old V0.5.4 raw host mapping missing')
s = s.replace(old, new, 1)

old = '''        } else if (cls == IDCMP_MOUSEMOVE) {
            LONG x = ((LONG)mx - gDestX) / gScale;
            LONG y = ((LONG)my - gDestY) / gScale;
            if (x < 0) x = 0; if (x >= (LONG)vMacScreenWidth) x = (LONG)vMacScreenWidth - 1;
            if (y < 0) y = 0; if (y >= (LONG)vMacScreenHeight) y = (LONG)vMacScreenHeight - 1;
            MyMousePositionSet((ui4r)x, (ui4r)y);
'''
new = '''        } else if (cls == IDCMP_MOUSEMOVE) {
            if (gMouseGrabbed) {
                LONG dx = (LONG)mx;
                LONG dy = (LONG)my;
                if (gScale > 1) {
                    if (dx > 0) dx = (dx + gScale - 1) / gScale;
                    else if (dx < 0) dx = -(((-dx) + gScale - 1) / gScale);
                    if (dy > 0) dy = (dy + gScale - 1) / gScale;
                    else if (dy < 0) dy = -(((-dy) + gScale - 1) / gScale);
                }
                gGrabGuestX += dx;
                gGrabGuestY += dy;
                if (gGrabGuestX < 0) gGrabGuestX = 0;
                if (gGrabGuestX >= (LONG)vMacScreenWidth)
                    gGrabGuestX = (LONG)vMacScreenWidth - 1;
                if (gGrabGuestY < 0) gGrabGuestY = 0;
                if (gGrabGuestY >= (LONG)vMacScreenHeight)
                    gGrabGuestY = (LONG)vMacScreenHeight - 1;
                MyMousePositionSet((ui4r)gGrabGuestX, (ui4r)gGrabGuestY);
                SetVMacPointerHidden(1);
            } else {
                LONG x = ((LONG)mx - gDestX) / gScale;
                LONG y = ((LONG)my - gDestY) / gScale;
                if (x < 0) x = 0;
                if (x >= (LONG)vMacScreenWidth) x = (LONG)vMacScreenWidth - 1;
                if (y < 0) y = 0;
                if (y >= (LONG)vMacScreenHeight) y = (LONG)vMacScreenHeight - 1;
                MyMousePositionSet((ui4r)x, (ui4r)y);
                UpdateVMacPointerVisibility((LONG)mx, (LONG)my);
            }
'''
if old not in s:
    raise SystemExit('absolute mousemove anchor missing')
s = s.replace(old, new, 1)

old = '''        } else if (cls == IDCMP_INACTIVEWINDOW) {
            DisconnectKeyCodes(0);
            MyMouseButtonSet(falseblnr);
'''
new = '''        } else if (cls == IDCMP_ACTIVEWINDOW) {
            UpdateVMacPointerVisibility((LONG)gWin->MouseX,
                (LONG)gWin->MouseY);
        } else if (cls == IDCMP_INACTIVEWINDOW) {
            DisconnectKeyCodes(0);
            MyMouseButtonSet(falseblnr);
            if (gMouseGrabbed) SetMouseGrabbed(0, "window inactive");
            else SetVMacPointerHidden(0);
'''
if old not in s:
    raise SystemExit('inactive window anchor missing')
s = s.replace(old, new, 1)

p.write_text(s)
