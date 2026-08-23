# SPDX-License-Identifier: GPL-2.0-only
# Future Retro Fusion modifications/build tooling for Mini vMac.
# Changed: 2026-08-22.
# Static extraction of the V0.5.15 runtime RTG patch.

from pathlib import Path
import sys,re
p=Path(sys.argv[1]); s=p.read_text()
if 'FRF_V054_RTG_FULLSCREEN_SELECTOR' in s:
    raise SystemExit(0)

# Marker/version.
marker='#define FRF_MINIVMAC_AMIGA68K_V040_FULL 1'
assert marker in s
s=s.replace(marker, marker+'\n#define FRF_V054_RTG_FULLSCREEN_SELECTOR 1',1)
s=re.sub(r'(?m)^#define AMIGA_PORT_TAG ".*"$', '#define AMIGA_PORT_TAG "MiniVMac-Amiga68k V0.5.4 RTG Fullscreen"', s, count=1)

# Globals.
anchor='static struct Window *gWin = NULL;\nstatic struct Screen *gNativeScreen = NULL;\n'
assert anchor in s
s=s.replace(anchor, '''static struct Window *gWin = NULL;\nstatic struct Screen *gNativeScreen = NULL;\nstatic struct Screen *gRTGScreen = NULL;\nstatic ULONG gRTGModeID = INVALID_ID;\nstatic ULONG gRTGModeW = 0;\nstatic ULONG gRTGModeH = 0;\nstatic UWORD gRTGModeDepth = 0;\nstatic int gRTGModeChosen = 0;\nstatic int gRequestRTGModeAtStart = 0;\n''', 1)

# Help text and runtime keys.
s=s.replace('''        "  --fullscreen      borderless RTG window on current public screen\\n"\n''',
'''        "  --fullscreen      dedicated RTG fullscreen using selected/current RTG mode\\n"\n        "  --screenmode      open ASL RTG ScreenMode requester, then fullscreen\\n"\n        "  --screenmode-id N use RTG ModeID N (hex 0x... accepted), then fullscreen\\n"\n''',1)
s=s.replace('''        "Runtime keys: F5 insert image, F6 eject last image, Ctrl+F10 quit\\n",''',
'''        "Host chords (plain keys go to Macintosh):\\n"\n        "  Ctrl+LAlt+F5   insert image\\n"\n        "  Ctrl+LAlt+F6   eject last image\\n"\n        "  Ctrl+LAlt+F10  quit\\n"\n        "  Ctrl+LAlt+F/F11 toggle RTG window/fullscreen\\n"\n        "  Ctrl+LAlt+M/F12 choose RTG screen mode + fullscreen\\n",''',1)

# Parse new CLI before --sound.
anchor='''        } else if (0 == strcmp(a, "--sound")) {\n            gSoundWanted = 1;\n'''
assert anchor in s
insert='''        } else if (0 == strcmp(a, "--screenmode")) {\n            gVideoMode = AMIGA_VIDEO_RTG;\n            gFullscreen = 1;\n            gFit = 1;\n            gRequestRTGModeAtStart = 1;\n        } else if (0 == strcmp(a, "--screenmode-id")) {\n            char *ep = NULL;\n            unsigned long id;\n            if (++i >= gArgc) {\n                fprintf(stderr, "%s: --screenmode-id needs a ModeID\\n", AMIGA_PORT_TAG);\n                return falseblnr;\n            }\n            id = strtoul(gArgv[i], &ep, 0);\n            if (ep == gArgv[i] || *ep != 0) {\n                fprintf(stderr, "%s: bad --screenmode-id: %s\\n", AMIGA_PORT_TAG, gArgv[i]);\n                return falseblnr;\n            }\n            gRTGModeID = (ULONG)id;\n            gRTGModeChosen = 1;\n            gVideoMode = AMIGA_VIDEO_RTG;\n            gFullscreen = 1;\n            gFit = 1;\n        } else if (0 == strncmp(a, "--screenmode-id=", 16)) {\n            char *ep = NULL;\n            unsigned long id = strtoul(a + 16, &ep, 0);\n            if (ep == a + 16 || *ep != 0) {\n                fprintf(stderr, "%s: bad --screenmode-id: %s\\n", AMIGA_PORT_TAG, a + 16);\n                return falseblnr;\n            }\n            gRTGModeID = (ULONG)id;\n            gRTGModeChosen = 1;\n            gVideoMode = AMIGA_VIDEO_RTG;\n            gFullscreen = 1;\n            gFit = 1;\n'''
s=s.replace(anchor, insert+anchor,1)

# Replace Screen_InitRTG structurally.
def end_func(text, brace):
    depth=0; st='code'; i=brace
    while i<len(text):
        c=text[i]; n=text[i+1] if i+1<len(text) else ''
        if st=='code':
            if c=='/' and n=='/': st='line'; i+=2; continue
            if c=='/' and n=='*': st='block'; i+=2; continue
            if c=='"': st='str'; i+=1; continue
            if c=="'": st='chr'; i+=1; continue
            if c=='{': depth+=1
            elif c=='}':
                depth-=1
                if depth==0: return i+1
            i+=1
        elif st=='line':
            if c=='\n': st='code'
            i+=1
        elif st=='block':
            if c=='*' and n=='/': st='code'; i+=2
            else: i+=1
        else:
            q='"' if st=='str' else "'"
            if c=='\\': i+=2
            elif c==q: st='code'; i+=1
            else: i+=1
    raise RuntimeError('unterminated')

sig='static blnr Screen_InitRTG(void)'
a=s.find(sig); assert a>=0
b=s.find('{',a); e=end_func(s,b)
new=r'''static blnr EnsureAslBase(void)
{
#if FRF_HAVE_ASL
    if (AslBase == NULL) AslBase = OpenLibrary("asl.library", 38);
    return (AslBase != NULL) ? trueblnr : falseblnr;
#else
    return falseblnr;
#endif
}

static blnr CurrentPublicRTGMode(ULONG *mode, ULONG *w, ULONG *h, UWORD *depth)
{
    struct Screen *pub;
    ULONG id;
    pub = LockPubScreen(NULL);
    if (pub == NULL) return falseblnr;
    id = GetVPModeID(&pub->ViewPort);
    if (id == INVALID_ID || !IsCyberModeID(id) ||
        !GetCyberMapAttr(pub->RastPort.BitMap, CYBRMATTR_ISCYBERGFX)) {
        UnlockPubScreen(NULL, pub);
        return falseblnr;
    }
    if (mode) *mode = id;
    if (w) *w = pub->Width;
    if (h) *h = pub->Height;
    if (depth) *depth = (UWORD)pub->RastPort.BitMap->Depth;
    UnlockPubScreen(NULL, pub);
    return trueblnr;
}

static blnr ValidateRTGMode(ULONG id)
{
    if (id == INVALID_ID) return falseblnr;
    if (!IsCyberModeID(id)) {
        fprintf(stderr, "%s: ModeID %08lx is not a CyberGraphX/P96 RTG mode\n",
            AMIGA_PORT_TAG, (unsigned long)id);
        return falseblnr;
    }
    return trueblnr;
}

static blnr SelectRTGScreenMode(void)
{
#if FRF_HAVE_ASL
    struct ScreenModeRequester *smr;
    ULONG initial = gRTGModeID;
    ULONG iw = gRTGModeW, ih = gRTGModeH;
    UWORD idepth = gRTGModeDepth;
    blnr ok = falseblnr;

    if (!EnsureAslBase()) {
        fprintf(stderr, "%s: asl.library unavailable; cannot choose RTG screen mode\n",
            AMIGA_PORT_TAG);
        return falseblnr;
    }
    if (!gRTGModeChosen) {
        (void)CurrentPublicRTGMode(&initial, &iw, &ih, &idepth);
    }
    if (iw == 0) iw = (ULONG)vMacScreenWidth;
    if (ih == 0) ih = (ULONG)vMacScreenHeight;
    if (idepth < 8) idepth = 8;

    smr = (struct ScreenModeRequester *)AllocAslRequestTags(ASL_ScreenModeRequest,
        ASLSM_TitleText, (ULONG)"Mini vMac: Select RTG Fullscreen Mode",
        ASLSM_DoWidth, TRUE,
        ASLSM_DoHeight, TRUE,
        ASLSM_DoDepth, TRUE,
        ASLSM_MinWidth, (ULONG)vMacScreenWidth,
        ASLSM_MinHeight, (ULONG)vMacScreenHeight,
        ASLSM_MinDepth, 8,
        ASLSM_InitialDisplayID, initial,
        ASLSM_InitialDisplayWidth, iw,
        ASLSM_InitialDisplayHeight, ih,
        ASLSM_InitialDisplayDepth, idepth,
        TAG_DONE);
    if (smr == NULL) return falseblnr;

    if (AslRequestTags(smr,
            gWin != NULL ? ASLSM_Window : TAG_IGNORE, (ULONG)gWin,
            TAG_DONE)) {
        if (ValidateRTGMode(smr->sm_DisplayID) &&
            smr->sm_DisplayWidth >= (ULONG)vMacScreenWidth &&
            smr->sm_DisplayHeight >= (ULONG)vMacScreenHeight) {
            gRTGModeID = smr->sm_DisplayID;
            gRTGModeW = smr->sm_DisplayWidth;
            gRTGModeH = smr->sm_DisplayHeight;
            gRTGModeDepth = smr->sm_DisplayDepth < 8 ? 8 : smr->sm_DisplayDepth;
            gRTGModeChosen = 1;
            fprintf(stderr,
                "%s: selected RTG ModeID=%08lx %lux%lu depth=%u\n",
                AMIGA_PORT_TAG, (unsigned long)gRTGModeID,
                (unsigned long)gRTGModeW, (unsigned long)gRTGModeH,
                (unsigned)gRTGModeDepth);
            ok = trueblnr;
        } else {
            fprintf(stderr, "%s: selected mode rejected; choose an RTG mode at least %lux%lu\n",
                AMIGA_PORT_TAG, (unsigned long)vMacScreenWidth,
                (unsigned long)vMacScreenHeight);
        }
    }
    FreeAslRequest(smr);
    return ok;
#else
    fprintf(stderr, "%s: this build has no ASL ScreenMode requester support\n",
        AMIGA_PORT_TAG);
    return falseblnr;
#endif
}

static void CloseRTGSurface(void)
{
    gVideoReady = 0;
    if (gWin != NULL) { CloseWindow(gWin); gWin = NULL; }
    if (gRTGScreen != NULL) { CloseScreen(gRTGScreen); gRTGScreen = NULL; }
    if (gRGB24 != NULL) { FreeVec(gRGB24); gRGB24 = NULL; gRGB24Bytes = 0; }
}

static blnr OpenRTGSurface(void)
{
    struct Screen *pub = NULL;
    ULONG sw = 0, sh = 0;
    ULONG isCyber;

    if (gFullscreen) {
        if (!gRTGModeChosen) {
            if (!CurrentPublicRTGMode(&gRTGModeID, &gRTGModeW, &gRTGModeH,
                    &gRTGModeDepth)) {
                fprintf(stderr, "%s: no current public RTG mode; use --screenmode\n",
                    AMIGA_PORT_TAG);
                return falseblnr;
            }
            gRTGModeChosen = 1;
        }
        if (!ValidateRTGMode(gRTGModeID)) return falseblnr;

        if (gRTGModeW == 0 || gRTGModeH == 0 || gRTGModeDepth < 8) {
            ULONG cw=0,ch=0; UWORD cd=0; ULONG cid=INVALID_ID;
            if (CurrentPublicRTGMode(&cid,&cw,&ch,&cd) && cid==gRTGModeID) {
                gRTGModeW=cw; gRTGModeH=ch; gRTGModeDepth=cd;
            }
        }
        if (gRTGModeDepth < 8) gRTGModeDepth = 8;

        gRTGScreen = OpenScreenTags(NULL,
            SA_DisplayID, gRTGModeID,
            SA_Width, gRTGModeW,
            SA_Height, gRTGModeH,
            SA_Depth, (ULONG)gRTGModeDepth,
            SA_Type, CUSTOMSCREEN,
            SA_Title, (ULONG)"Mini vMac RTG Fullscreen",
            SA_ShowTitle, FALSE,
            SA_Quiet, TRUE,
            TAG_DONE);
        if (gRTGScreen == NULL) {
            /* Some RTG drivers want ModeID+Depth and choose exact dimensions. */
            gRTGScreen = OpenScreenTags(NULL,
                SA_DisplayID, gRTGModeID,
                SA_Depth, (ULONG)gRTGModeDepth,
                SA_Type, CUSTOMSCREEN,
                SA_Title, (ULONG)"Mini vMac RTG Fullscreen",
                SA_ShowTitle, FALSE,
                SA_Quiet, TRUE,
                TAG_DONE);
        }
        if (gRTGScreen == NULL) {
            fprintf(stderr, "%s: failed to open RTG custom screen ModeID=%08lx\n",
                AMIGA_PORT_TAG, (unsigned long)gRTGModeID);
            return falseblnr;
        }
        sw = gRTGScreen->Width;
        sh = gRTGScreen->Height;
        gRTGModeW = sw; gRTGModeH = sh;
        gRTGModeDepth = (UWORD)gRTGScreen->RastPort.BitMap->Depth;

        gScale = FitScaleForScreen(sw, sh, 0);
        gOutputW = (ULONG)vMacScreenWidth * (ULONG)gScale;
        gOutputH = (ULONG)vMacScreenHeight * (ULONG)gScale;
        gDestX = sw > gOutputW ? (LONG)(sw - gOutputW) / 2 : 0;
        gDestY = sh > gOutputH ? (LONG)(sh - gOutputH) / 2 : 0;

        gWin = OpenWindowTags(NULL,
            WA_CustomScreen, (ULONG)gRTGScreen,
            WA_Left, 0, WA_Top, 0,
            WA_Width, sw, WA_Height, sh,
            WA_Borderless, TRUE, WA_Backdrop, TRUE,
            WA_Activate, TRUE, WA_RMBTrap, TRUE, WA_ReportMouse, TRUE,
            WA_SimpleRefresh, TRUE,
            WA_IDCMP, IDCMP_RAWKEY | IDCMP_MOUSEBUTTONS | IDCMP_MOUSEMOVE |
                      IDCMP_ACTIVEWINDOW | IDCMP_INACTIVEWINDOW,
            TAG_DONE);
    } else {
        pub = LockPubScreen(NULL);
        if (pub == NULL) return falseblnr;
        sw = pub->Width; sh = pub->Height;
        if (gFit) gScale = FitScaleForScreen(sw, sh, 1);
        gOutputW = (ULONG)vMacScreenWidth * (ULONG)gScale;
        gOutputH = (ULONG)vMacScreenHeight * (ULONG)gScale;
        if (gOutputW + 32UL > sw || gOutputH + 64UL > sh) {
            gScale = FitScaleForScreen(sw, sh, 1);
            gOutputW = (ULONG)vMacScreenWidth * (ULONG)gScale;
            gOutputH = (ULONG)vMacScreenHeight * (ULONG)gScale;
        }
        gWin = OpenWindowTags(NULL,
            WA_PubScreen, (ULONG)pub,
            WA_Title, (ULONG)"Mini vMac - AmigaOS 68k RTG",
            WA_AutoAdjust, TRUE,
            WA_InnerWidth, gOutputW,
            WA_InnerHeight, gOutputH,
            WA_IDCMP, IDCMP_RAWKEY | IDCMP_MOUSEBUTTONS | IDCMP_MOUSEMOVE |
                      IDCMP_CLOSEWINDOW | IDCMP_ACTIVEWINDOW | IDCMP_INACTIVEWINDOW,
            WA_Flags, WFLG_DRAGBAR | WFLG_DEPTHGADGET | WFLG_CLOSEGADGET |
                      WFLG_SMART_REFRESH | WFLG_ACTIVATE | WFLG_RMBTRAP |
                      WFLG_REPORTMOUSE,
            TAG_DONE);
        if (gWin != NULL) {
            gDestX = gWin->BorderLeft;
            gDestY = gWin->BorderTop;
        }
        UnlockPubScreen(NULL, pub);
    }

    if (gWin == NULL) {
        if (gRTGScreen != NULL) { CloseScreen(gRTGScreen); gRTGScreen=NULL; }
        return falseblnr;
    }

    isCyber = GetCyberMapAttr(gWin->RPort->BitMap, CYBRMATTR_ISCYBERGFX);
    if (!isCyber) {
        fprintf(stderr, "%s: opened surface is not CyberGraphX/P96 RTG\n", AMIGA_PORT_TAG);
        CloseRTGSurface();
        return falseblnr;
    }

    gRGB24Bytes = gOutputW * gOutputH * 3UL;
    gRGB24 = (UBYTE *)AllocVec(gRGB24Bytes, MEMF_ANY | MEMF_CLEAR);
    if (gRGB24 == NULL) { CloseRTGSurface(); return falseblnr; }
    if (gFullscreen) SetRast(gWin->RPort, 0);

    fprintf(stderr, "%s: RTG %s ModeID=%08lx screen=%lux%lu depth=%u guest=%lux%lu scale=%d at %ld,%ld\n",
        AMIGA_PORT_TAG, gFullscreen ? "FULLSCREEN" : "WINDOWED",
        (unsigned long)(gFullscreen ? gRTGModeID : GetVPModeID(&gWin->WScreen->ViewPort)),
        (unsigned long)sw, (unsigned long)sh,
        (unsigned)gWin->RPort->BitMap->Depth,
        (unsigned long)vMacScreenWidth, (unsigned long)vMacScreenHeight,
        gScale, gDestX, gDestY);
    return trueblnr;
}

static blnr ReopenRTGSurface(int wantFullscreen)
{
    int oldFullscreen = gFullscreen;
    CloseRTGSurface();
    gFullscreen = wantFullscreen ? 1 : 0;
    if (!OpenRTGSurface()) {
        fprintf(stderr, "%s: RTG mode switch failed; attempting previous mode\n",
            AMIGA_PORT_TAG);
        gFullscreen = oldFullscreen;
        if (!OpenRTGSurface()) return falseblnr;
    }
    gVideoReady = 1;
    ScreenChangedAll();
    return trueblnr;
}

static void ToggleRTGFullscreen(void)
{
    if (gVideoMode != AMIGA_VIDEO_RTG) return;
    (void)ReopenRTGSurface(!gFullscreen);
}

static void ChooseRTGModeAndFullscreen(void)
{
    if (gVideoMode != AMIGA_VIDEO_RTG) return;
    if (SelectRTGScreenMode()) (void)ReopenRTGSurface(1);
}

static blnr Screen_InitRTG(void)
{
    CyberGfxBase = OpenLibrary("cybergraphics.library", 40);
    if (CyberGfxBase == NULL) {
        fprintf(stderr, "%s: cybergraphics.library V40+ not available\n", AMIGA_PORT_TAG);
        return falseblnr;
    }
    if (gRequestRTGModeAtStart) {
        if (!SelectRTGScreenMode()) {
            fprintf(stderr, "%s: screen-mode selection cancelled; using current RTG mode\n",
                AMIGA_PORT_TAG);
        }
    }
    return OpenRTGSurface();
}'''
s=s[:a]+new+s[e:]

# Screen_UnInit: close RTG custom screen too, avoid duplicate gRGB freeing after CloseRTGSurface.
old='''static void Screen_UnInit(void)\n{\n    gVideoReady = 0;\n    if (gWin != NULL) { CloseWindow(gWin); gWin = NULL; }\n    if (gNativeScreen != NULL) { CloseScreen(gNativeScreen); gNativeScreen = NULL; }\n    if (gRGB24 != NULL) { FreeVec(gRGB24); gRGB24 = NULL; gRGB24Bytes = 0; }\n    if (CyberGfxBase != NULL) { CloseLibrary(CyberGfxBase); CyberGfxBase = NULL; }\n'''
assert old in s
new_un='''static void Screen_UnInit(void)\n{\n    gVideoReady = 0;\n    if (gVideoMode == AMIGA_VIDEO_RTG) CloseRTGSurface();\n    else {\n        if (gWin != NULL) { CloseWindow(gWin); gWin = NULL; }\n        if (gRGB24 != NULL) { FreeVec(gRGB24); gRGB24 = NULL; gRGB24Bytes = 0; }\n    }\n    if (gNativeScreen != NULL) { CloseScreen(gNativeScreen); gNativeScreen = NULL; }\n    if (gRTGScreen != NULL) { CloseScreen(gRTGScreen); gRTGScreen = NULL; }\n    if (CyberGfxBase != NULL) { CloseLibrary(CyberGfxBase); CyberGfxBase = NULL; }\n'''
s=s.replace(old,new_un,1)

# Host chord helper before PollAmigaEvents.
anchor='''static void PollAmigaEvents(void)\n{\n'''
assert anchor in s
helper=r'''static blnr HostCommandChord(UWORD qual)
{
    return ((qual & IEQUALIFIER_CONTROL) != 0 &&
            (qual & IEQUALIFIER_LALT) != 0) ? trueblnr : falseblnr;
}

static void PollAmigaEvents(void)
{
'''
s=s.replace(anchor,helper,1)

# Replace raw key host interceptions.
old='''            if (raw == 0x54) { if (down) RequestDiskImage(); continue; }\n            if (raw == 0x55) { if (down) EjectLastHostDisk(); continue; }\n            if (raw == 0x59 && down && (qual & IEQUALIFIER_CONTROL)) {\n                ForceMacOff = trueblnr; continue;\n            }\n'''
assert old in s
newkeys='''            if (down && HostCommandChord(qual)) {\n                if (raw == 0x54) { RequestDiskImage(); continue; } /* F5 */\n                if (raw == 0x55) { EjectLastHostDisk(); continue; } /* F6 */\n                if (raw == 0x59) { ForceMacOff = trueblnr; continue; } /* F10 */\n                if (raw == 0x23 || raw == 0x4B) { ToggleRTGFullscreen(); continue; } /* F / F11 */\n                if (raw == 0x37 || raw == 0x6F) { ChooseRTGModeAndFullscreen(); continue; } /* M / F12 */\n            }\n'''
s=s.replace(old,newkeys,1)

# Input init shouldn't reopen asl if startup selector already did.
old='''#if FRF_HAVE_ASL\n    AslBase = OpenLibrary("asl.library", 38);\n    if (AslBase == NULL) fprintf(stderr, "%s: asl.library unavailable; F5 requester disabled\\n", AMIGA_PORT_TAG);\n#endif\n'''
assert old in s
new='''#if FRF_HAVE_ASL\n    if (AslBase == NULL) AslBase = OpenLibrary("asl.library", 38);\n    if (AslBase == NULL) fprintf(stderr, "%s: asl.library unavailable; host requesters disabled\\n", AMIGA_PORT_TAG);\n#endif\n'''
s=s.replace(old,new,1)

p.write_text(s)
