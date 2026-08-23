/* Modified for the Future Retro Fusion AmigaOS 68k port; changed 2026-08-22.
 * Distributed as part of this Mini vMac derivative under GNU GPL version 2 only.
 */
/* FRF_V042D_DISK0_SLOT0_FIX */
/* FRF_V042E_PER_SLOT_PATH_FIX */
/*
 * OSGLUAMG_FULL.c - Mini vMac 36.04 AmigaOS 68k full-feature host glue
 *
 * Copyright (C) 2026 Future Retro Fusion / contributors to this port
 * GPL-2.0-only, matching Mini vMac 36.04.
 *
 * V0.4 goals:
 * - Mac Plus and Macintosh II configurations from one host layer
 * - depth 0..5 guest framebuffer presentation through CyberGraphX/P96
 * - optional 640x512 PAL Hires Interlace 4-plane native output for
 *   monochrome and 4-bit/16-colour guests
 * - integer RTG scaling, fit and borderless fullscreen
 * - arbitrary ROM and disk-image paths on the command line
 * - ASL live insert (F5) and host eject (F6)
 * - AHI mono output at Mini vMac's native ~22.255 kHz sample rate
 * - timer.device/EClock paced scheduling without a permanent busy spin
 */

#include "CNFGRAPI.h"
#include "SYSDEPNS.h"
#include "ENDIANAC.h"
#include "MYOSGLUE.h"
#include "STRCONST.h"

#include <exec/types.h>
#include <exec/libraries.h>
#include <exec/memory.h>
#include <exec/io.h>
#include <exec/ports.h>
#include <intuition/intuition.h>
#include <intuition/intuitionbase.h>
#include <graphics/rastport.h>
#include <graphics/gfx.h>
#include <graphics/gfxbase.h>
#include <graphics/view.h>
#include <graphics/displayinfo.h>
#include <graphics/modeid.h>
#include <devices/inputevent.h>
#include <devices/timer.h>
#include <cybergraphx/cybergraphics.h>

#ifndef FRF_HAVE_ASL
#define FRF_HAVE_ASL 0
#endif
#ifndef FRF_HAVE_AHI
#define FRF_HAVE_AHI 0
#endif

#if FRF_HAVE_ASL
#include <libraries/asl.h>
#include <proto/asl.h>
#endif

#if MySoundEnabled && FRF_HAVE_AHI
#include <devices/ahi.h>
#endif

#include <proto/exec.h>
#include <proto/intuition.h>
#include <proto/graphics.h>
#include <proto/cybergraphics.h>
#include <proto/timer.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <stdint.h>

struct IntuitionBase *IntuitionBase = NULL;
struct GfxBase *GfxBase = NULL;
struct Library *CyberGfxBase = NULL;
struct Device *TimerBase = NULL;
#if FRF_HAVE_ASL
struct Library *AslBase = NULL;
#endif

#define FRF_MINIVMAC_AMIGA68K_V040_FULL 1
#define FRF_V054_RTG_FULLSCREEN_SELECTOR 1
#define FRF_V056_MOUSE_GRAB 1
#define FRF_V057_PAUSE_MULTI_INSTANCE 1
#define FRF_V058_HOST_PAUSE_GATE 1
#define FRF_V0510_SCREENMODE_HOTKEY_S 1\n#define FRF_V0518_GCC6_HEADER_COMPAT 1
#define AMIGA_PORT_TAG "MiniVMac-Amiga68k V0.5.19 MacII256Color"
#define AMIGA_TICK_US 16626UL
#define AMIGA_NATIVE_W 640
#define AMIGA_NATIVE_H 512
#define AMIGA_NATIVE_DEPTH 4
#define AMIGA_MAX_SCALE 4
#define SOUND_SAMPLERATE 22255UL
#define SOUND_BLOCK_SAMPLES 512UL

#ifndef IECODE_UP_PREFIX
#define IECODE_UP_PREFIX 0x80
#endif

static struct Window *gWin = NULL;
static struct Screen *gNativeScreen = NULL;
static struct Screen *gRTGScreen = NULL;
static ULONG gRTGModeID = INVALID_ID;
static ULONG gRTGModeW = 0;
static ULONG gRTGModeH = 0;
static UWORD gRTGModeDepth = 0;
static int gRTGModeChosen = 0;
static int gRequestRTGModeAtStart = 0;

static int gMouseGrabbed = 0;
static LONG gGrabGuestX = 0;
static LONG gGrabGuestY = 0;
static UWORD *gBlankPointer = NULL;
static int gPointerHidden = 0;

static void MouseHostWindowOpened(void);
static void MouseHostWindowClosing(void);
static void ToggleMouseGrab(void);
static UBYTE *gRGB24 = NULL;
static ULONG gRGB24Bytes = 0;
static int gVideoReady = 0;
static int gScale = 1;
static int gFit = 0;
static int gFullscreen = 0;
static LONG gDestX = 0;
static LONG gDestY = 0;
static ULONG gOutputW = 0;
static ULONG gOutputH = 0;
static int gSoundWanted = 1;

static int gArgc = 0;
static char **gArgv = NULL;
static char *gRomPath = NULL;
static char *gDiskArgs[32];
static int gDiskArgCount = 0;


/* V0.5.7 multi-instance host configuration. All state is per process. */
static char *gInstanceName = NULL;
static char *gInstanceDiskDir = NULL;
static int gForceReadOnlyDisks = 0;
static char gHostWindowTitle[192];

/*
 * V0.5.8 authoritative host pause.
 *
 * V0.5.7 toggled the core SpeedStopped flag and relied on the existing
 * scheduler state transition to observe it. The Amiga host pause now has
 * its own state and is enforced directly in WaitForNextTick().
 */
static int gHostPaused = 0;
static int gHostPauseApplied = 0;

static void UpdateHostWindowTitle(void);
static void ToggleSystemPause(void);

enum {
    AMIGA_VIDEO_RTG = 0,
    AMIGA_VIDEO_NATIVE16 = 1
};
static int gVideoMode = AMIGA_VIDEO_RTG;

GLOBALOSGLUPROC MyMoveBytes(anyp srcPtr, anyp destPtr, si5b byteCount)
{
    (void)memmove((char *)destPtr, (char *)srcPtr, (size_t)byteCount);
}

#define NeedCell2PlainAsciiMap 1
#include "INTLCHAR.h"

#if dbglog_HAVE
#define dbglog_ToStdErr 0
static FILE *dbglog_File = NULL;
static blnr dbglog_open0(void)
{
    dbglog_File = fopen("MiniVMacAmiga68k.log", "w");
    return (NULL != dbglog_File);
}
static void dbglog_write0(char *s, uimr L)
{
    if (dbglog_File != NULL) (void)fwrite(s, 1, L, dbglog_File);
}
static void dbglog_close0(void)
{
    if (dbglog_File != NULL) { fclose(dbglog_File); dbglog_File = NULL; }
}
#endif

#if !dbglog_HAVE
#define WriteExtraErr(s) do { fprintf(stderr, "%s: %s\n", AMIGA_PORT_TAG, (s)); } while (0)
#else
static void WriteExtraErr(char *s)
{
    dbglog_writeCStr("*** error: ");
    dbglog_writeCStr(s);
    dbglog_writeReturn();
}
#endif

#define WantColorTransValid 1
#include "COMOSGLU.h"
#if IncludePbufs
#include "PBUFSTDC.h"
#endif
#include "CONTROLM.h"

static void NativeStrFromCStr(char *r, char *s)
{
    ui3b ps[ClStrMaxLength];
    int i, L;
    ClStrFromSubstCStr(&L, ps, s);
    for (i = 0; i < L; ++i) r[i] = Cell2PlainAsciiMap[ps[i]];
    r[L] = 0;
}

#if IncludePbufs
static tMacErr NativeTextToMacRomanPbuf(char *x, tPbuf *r)
{
    size_t i, L;
    ui3p p;
    if (x == NULL) return mnvm_miscErr;
    L = strlen(x);
    p = (ui3p)malloc(L);
    if (p == NULL && L != 0) return mnvm_miscErr;
    for (i = 0; i < L; ++i) {
        unsigned char c = (unsigned char)x[i];
        if (c == '\n') c = 13;
        if (c >= 128) c = '?';
        p[i] = (ui3b)c;
    }
    return PbufNewFromPtr(p, (ui5b)L, r);
}

static blnr MacRomanTextToNativePtr(tPbuf i, blnr addNull, ui3p *r)
{
    ui5r L;
    ui3p src;
    ui3p dst;
    ui5r j;
    if (mnvm_noErr != PbufGetSize(i, &L)) return falseblnr;
    src = PbufLock(i);
    if (src == nullpr) return falseblnr;
    dst = (ui3p)malloc((size_t)L + (addNull ? 1U : 0U));
    if (dst == nullpr && (L != 0 || addNull)) return falseblnr;
    for (j = 0; j < L; ++j) {
        ui3b c = src[j];
        if (c == 13) c = '\n';
        if (c >= 128) c = '?';
        dst[j] = c;
    }
    if (addNull) dst[L] = 0;
    PbufUnlock(i);
    *r = dst;
    return trueblnr;
}
#endif

/* ------------------------------------------------------------------------- */
/* Command line                                                              */
/* ------------------------------------------------------------------------- */

static void PrintUsage(void)
{
    fprintf(stderr,
        "%s\n"
        "Usage: MiniVMac... [options] [disk images...]\n"
        "  --rom PATH        ROM file (otherwise generated model default)\n"
        "  --disk PATH       insert raw/DC42 disk image; repeatable\n"
        "  --rtg             CyberGraphX/P96 window output (default)\n"
        "  --native16        native PAL 640x512x4 planar when compatible\n"
        "  --scale N         RTG integer scale 1..4\n"
        "  --fit             choose largest integer RTG scale that fits\n"
        "  --fullscreen      dedicated RTG fullscreen using selected/current RTG mode\n"
        "  --screenmode      open ASL RTG ScreenMode requester, then fullscreen\n"
        "  --screenmode-id N use RTG ModeID N (hex 0x... accepted), then fullscreen\n"
        "  --sound           enable AHI output when compiled/available\n"
        "  --nosound         suppress host sound output\n"
        "  --instance NAME   label this emulator instance/window\n"
        "  --instance-dir P  use P/disk0.dsk, P/disk1.dsk, ...\n"
        "  --disk-dir P      alias for --instance-dir\n"
        "  --readonly-disks  force disk images read-only (safe sharing)\n"
        "  --paused          start with Macintosh CPU paused\n"
        "  --help            show this text\n"
        "Host chords (plain keys go to Macintosh):\n"
        "  Ctrl+LAlt+F5  insert image\n"
        "  Ctrl+LAlt+F6  eject last image\n"
        "  Ctrl+LAlt+F10 quit\n"
        "  Ctrl+LAlt+U   toggle RTG window/fullscreen\n"
        "  Ctrl+LAlt+S   choose RTG screen mode + fullscreen\n"
        "  Ctrl+LAlt+G   grab/release mouse\n"
        "  Ctrl+LAlt+P   pause/resume Macintosh system\n",
        AMIGA_PORT_TAG);
}

static blnr ParseScale(const char *s)
{
    long n = strtol(s, NULL, 10);
    if (n < 1 || n > AMIGA_MAX_SCALE) return falseblnr;
    gScale = (int)n;
    gFit = 0;
    return trueblnr;
}

static blnr ScanCommandLine(void)
{
    int i;
    for (i = 1; i < gArgc; ++i) {
        char *a = gArgv[i];
        if (0 == strcmp(a, "--help") || 0 == strcmp(a, "-h")) {
            PrintUsage();
            return falseblnr;
        } else if (0 == strcmp(a, "--rtg")) {
            gVideoMode = AMIGA_VIDEO_RTG;
        } else if (0 == strcmp(a, "--native16")) {
            gVideoMode = AMIGA_VIDEO_NATIVE16;
        } else if (0 == strcmp(a, "--fit")) {
            gFit = 1;
        } else if (0 == strcmp(a, "--fullscreen")) {
            gFullscreen = 1;
            gFit = 1;
        } else if (0 == strcmp(a, "--screenmode")) {
            gVideoMode = AMIGA_VIDEO_RTG;
            gFullscreen = 1;
            gFit = 1;
            gRequestRTGModeAtStart = 1;
        } else if (0 == strcmp(a, "--screenmode-id")) {
            char *ep = NULL;
            unsigned long id;
            if (++i >= gArgc) {
                fprintf(stderr, "%s: --screenmode-id needs a ModeID\n", AMIGA_PORT_TAG);
                return falseblnr;
            }
            id = strtoul(gArgv[i], &ep, 0);
            if (ep == gArgv[i] || *ep != 0) {
                fprintf(stderr, "%s: bad --screenmode-id: %s\n", AMIGA_PORT_TAG, gArgv[i]);
                return falseblnr;
            }
            gRTGModeID = (ULONG)id;
            gRTGModeChosen = 1;
            gVideoMode = AMIGA_VIDEO_RTG;
            gFullscreen = 1;
            gFit = 1;
        } else if (0 == strncmp(a, "--screenmode-id=", 16)) {
            char *ep = NULL;
            unsigned long id = strtoul(a + 16, &ep, 0);
            if (ep == a + 16 || *ep != 0) {
                fprintf(stderr, "%s: bad --screenmode-id: %s\n", AMIGA_PORT_TAG, a + 16);
                return falseblnr;
            }
            gRTGModeID = (ULONG)id;
            gRTGModeChosen = 1;
            gVideoMode = AMIGA_VIDEO_RTG;
            gFullscreen = 1;
            gFit = 1;
        } else if (0 == strcmp(a, "--sound")) {
            gSoundWanted = 1;
        } else if (0 == strcmp(a, "--nosound")) {
            gSoundWanted = 0;
        } else if (0 == strcmp(a, "--instance")) {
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
            gHostPaused = 1;
        } else if (0 == strcmp(a, "--rom") || 0 == strcmp(a, "-r")) {
            if (++i >= gArgc) { fprintf(stderr, "%s: --rom needs a path\n", AMIGA_PORT_TAG); return falseblnr; }
            gRomPath = gArgv[i];
        } else if (0 == strncmp(a, "--rom=", 6)) {
            gRomPath = a + 6;
        } else if (0 == strcmp(a, "--disk")) {
            if (++i >= gArgc) { fprintf(stderr, "%s: --disk needs a path\n", AMIGA_PORT_TAG); return falseblnr; }
            if (gDiskArgCount < 32) gDiskArgs[gDiskArgCount++] = gArgv[i];
        } else if (0 == strncmp(a, "--disk=", 7)) {
            if (gDiskArgCount < 32) gDiskArgs[gDiskArgCount++] = a + 7;
        } else if (0 == strcmp(a, "--scale")) {
            if (++i >= gArgc || !ParseScale(gArgv[i])) {
                fprintf(stderr, "%s: --scale must be 1..4\n", AMIGA_PORT_TAG);
                return falseblnr;
            }
        } else if (0 == strncmp(a, "--scale=", 8)) {
            if (!ParseScale(a + 8)) {
                fprintf(stderr, "%s: --scale must be 1..4\n", AMIGA_PORT_TAG);
                return falseblnr;
            }
        } else if (a[0] == '-') {
            fprintf(stderr, "%s: unknown option: %s\n", AMIGA_PORT_TAG, a);
            PrintUsage();
            return falseblnr;
        } else {
            if (gDiskArgCount < 32) gDiskArgs[gDiskArgCount++] = a;
        }
    }
    return trueblnr;
}

/* ------------------------------------------------------------------------- */
/* Disk images                                                               */
/* ------------------------------------------------------------------------- */

#define NotAfileRef NULL
static FILE *Drives[NumDrives];
#if IncludeSonyGetName || IncludeSonyNew
static char *DriveNames[NumDrives];
#endif

/* FRF_V042_DRIVE_ENUMERATION_FIX */
static char *FRFHostDrivePaths[NumDrives];

static int FRFPathFoldChar(int c)
{
    if (c >= 'A' && c <= 'Z') c += ('a' - 'A');
    if (c == '\\') c = '/';
    return c;
}

static const char *FRFSkipLocalPrefix(const char *p)
{
    while (p != NULL && p[0] == '.' && (p[1] == '/' || p[1] == '\\')) p += 2;
    return p;
}

static blnr FRFPathSame(const char *a, const char *b)
{
    int ca, cb;
    a = FRFSkipLocalPrefix(a); b = FRFSkipLocalPrefix(b);
    if (a == NULL || b == NULL) return falseblnr;
    for (;;) {
        ca = FRFPathFoldChar((unsigned char)*a++);
        cb = FRFPathFoldChar((unsigned char)*b++);
        if (ca != cb) return falseblnr;
        if (ca == 0) return trueblnr;
    }
}

static const char *FRFBaseName(const char *p)
{
    const char *base=p;
    if (p == NULL) return "";
    while (*p) { if (*p == '/' || *p == '\\' || *p == ':') base=p+1; ++p; }
    return base;
}

static blnr FRFExplicitBaseNameListed(const char *name)
{
    int i;
    for (i=0; i<gDiskArgCount; ++i)
        if (FRFPathSame(FRFBaseName(gDiskArgs[i]), name)) return trueblnr;
    return falseblnr;
}

static blnr FRFDiskPathAlreadyInserted(const char *path, tDrive *which)
{
    tDrive i;
    for (i=0; i<NumDrives; ++i) {
        if (FRFHostDrivePaths[i] != NULL && FRFPathSame(FRFHostDrivePaths[i], path)) {
            if (which != nullpr) *which=i;
            return trueblnr;
        }
    }
    return falseblnr;
}

static void FRFRememberHostDrivePath(tDrive d, const char *path)
{
    size_t n;
    if (d >= NumDrives || path == NULL) return;
    if (FRFHostDrivePaths[d] != NULL) { free(FRFHostDrivePaths[d]); FRFHostDrivePaths[d]=NULL; }
    n=strlen(path); FRFHostDrivePaths[d]=(char *)malloc(n+1);
    if (FRFHostDrivePaths[d] != NULL) memcpy(FRFHostDrivePaths[d], path, n+1);
}

static void FRFForgetHostDrivePath(tDrive d)
{
    if (d < NumDrives && FRFHostDrivePaths[d] != NULL) { free(FRFHostDrivePaths[d]); FRFHostDrivePaths[d]=NULL; }
}

static void FRFDumpHostDriveTable(const char *why)
{
    tDrive i;
    fprintf(stderr, "%s: host drive table (%s), NumDrives=%u insertedMask=%08lx\n",
        AMIGA_PORT_TAG, why, (unsigned)NumDrives, (unsigned long)vSonyInsertedMask);
    for (i=0; i<NumDrives; ++i)
        if (vSonyIsInserted(i) || FRFHostDrivePaths[i] != NULL)
            fprintf(stderr, "%s:   slot %u inserted=%u path=%s\n", AMIGA_PORT_TAG,
                (unsigned)i, (unsigned)(vSonyIsInserted(i)?1:0),
                FRFHostDrivePaths[i] != NULL ? FRFHostDrivePaths[i] : "(unknown)");
}

static void InitDrives(void)
{
    tDrive i;
    for (i = 0; i < NumDrives; ++i) {
        Drives[i] = NotAfileRef;
        FRFHostDrivePaths[i] = NULL;
#if IncludeSonyGetName || IncludeSonyNew
        DriveNames[i] = NULL;
#endif
    }
}

GLOBALOSGLUFUNC tMacErr vSonyTransfer(blnr IsWrite, ui3p Buffer,
    tDrive Drive_No, ui5r Sony_Start, ui5r Sony_Count, ui5r *Sony_ActCount)
{
    tMacErr err = mnvm_miscErr;
    FILE *f;
    ui5r done = 0;
    if (Drive_No >= NumDrives) return mnvm_nsDrvErr;
    f = Drives[Drive_No];
    if (f != NULL && 0 == fseek(f, (long)Sony_Start, SEEK_SET)) {
        done = IsWrite ? (ui5r)fwrite(Buffer, 1, Sony_Count, f)
                       : (ui5r)fread(Buffer, 1, Sony_Count, f);
        if (done == Sony_Count) {
            if (IsWrite) fflush(f);
            err = mnvm_noErr;
        }
    }
    if (Sony_ActCount != nullpr) *Sony_ActCount = done;
    return err;
}

GLOBALOSGLUFUNC tMacErr vSonyGetSize(tDrive Drive_No, ui5r *Sony_Count)
{
    FILE *f;
    long here, n;
    if (Drive_No >= NumDrives) return mnvm_nsDrvErr;
    f = Drives[Drive_No];
    if (f == NULL) return mnvm_offLinErr;
    here = ftell(f);
    if (fseek(f, 0, SEEK_END) != 0) return mnvm_miscErr;
    n = ftell(f);
    if (here >= 0) (void)fseek(f, here, SEEK_SET);
    if (n < 0) return mnvm_miscErr;
    *Sony_Count = (ui5r)n;
    return mnvm_noErr;
}

static tMacErr vSonyEject0(tDrive Drive_No, blnr deleteit)
{
    FILE *f;
    if (Drive_No >= NumDrives) return mnvm_nsDrvErr;
    f = Drives[Drive_No];
    if (f == NULL) return mnvm_offLinErr;
    DiskEjectedNotify(Drive_No);
    FRFForgetHostDrivePath(Drive_No);
    fclose(f);
    Drives[Drive_No] = NULL;
#if IncludeSonyGetName || IncludeSonyNew
    if (DriveNames[Drive_No] != NULL) {
        if (deleteit) remove(DriveNames[Drive_No]);
        free(DriveNames[Drive_No]);
        DriveNames[Drive_No] = NULL;
    }
#else
    (void)deleteit;
#endif
    return mnvm_noErr;
}

GLOBALOSGLUFUNC tMacErr vSonyEject(tDrive Drive_No)
{
    return vSonyEject0(Drive_No, falseblnr);
}

#if IncludeSonyNew
GLOBALOSGLUFUNC tMacErr vSonyEjectDelete(tDrive Drive_No)
{
    return vSonyEject0(Drive_No, trueblnr);
}
#endif

static void UnInitDrives(void)
{
    tDrive i;
    for (i = 0; i < NumDrives; ++i)
        if (vSonyIsInserted(i)) (void)vSonyEject(i);
}

#if IncludeSonyGetName
GLOBALOSGLUFUNC tMacErr vSonyGetName(tDrive Drive_No, tPbuf *r)
{
    char *p;
    char *s;
    if (Drive_No >= NumDrives) return mnvm_nsDrvErr;
    p = DriveNames[Drive_No];
    if (p == NULL) return mnvm_miscErr;
    s = strrchr(p, '/');
    if (s == NULL) s = strrchr(p, ':');
    if (s == NULL) s = p; else ++s;
    return NativeTextToMacRomanPbuf(s, r);
}
#endif

static blnr Sony_Insert0(FILE *f, blnr locked, char *path)
{
    tDrive d;
    if (!FirstFreeDisk(&d)) {
        MacMsg(kStrTooManyImagesTitle, kStrTooManyImagesMessage, falseblnr);
        fclose(f);
        return falseblnr;
    }
    Drives[d] = f;
    FRFRememberHostDrivePath(d, path);
    DiskInsertNotify(d, locked);
#if IncludeSonyGetName || IncludeSonyNew
    DriveNames[d] = (char *)malloc(strlen(path) + 1);
    if (DriveNames[d] != NULL) strcpy(DriveNames[d], path);
#else
    (void)path;
#endif
    fprintf(stderr, "%s: inserted drive %u: %s%s\n", AMIGA_PORT_TAG,
        (unsigned)d, path, locked ? " [read-only]" : "");
    return trueblnr;
}

static blnr FRF42eBuildDiskPath(char *dst, size_t cap,
    unsigned slot, blnr progdir)
{
    const char *prefix = progdir ? "PROGDIR:disk" : "disk";
    char digits[12];
    unsigned n = slot;
    unsigned nd = 0;
    size_t plen;
    size_t need;
    unsigned j;

    if (dst == NULL || cap == 0)
        return falseblnr;

    do {
        digits[nd++] = (char)('0' + (n % 10));
        n /= 10;
    } while (n != 0 && nd < sizeof(digits));

    plen = strlen(prefix);
    need = plen + nd + 4 + 1; /* ".dsk" + NUL */
    if (need > cap)
        return falseblnr;

    memcpy(dst, prefix, plen);
    for (j = 0; j < nd; ++j)
        dst[plen + j] = digits[nd - 1 - j];

    memcpy(dst + plen + nd, ".dsk", 5);
    return trueblnr;
}

static blnr Sony_InsertExactDisk0Slot(char *path, tDrive d, blnr silentfail)
{
    blnr locked = falseblnr;
    tDrive prior;
    FILE *f;

    if (path == NULL || path[0] == 0 || d >= NumDrives)
        return falseblnr;

    if (vSonyIsInserted(d)) {
        fprintf(stderr,
            "%s V0.4.2d: slot %u already occupied, refusing %s\n",
            AMIGA_PORT_TAG, (unsigned)d, path);
        return falseblnr;
    }

    if (FRFDiskPathAlreadyInserted(path, &prior)) {
        fprintf(stderr,
            "%s V0.4.2d: duplicate path suppressed: %s already slot %u\n",
            AMIGA_PORT_TAG, path, (unsigned)prior);
        return trueblnr;
    }

    f = gForceReadOnlyDisks ? NULL : fopen(path, "rb+");
    if (f == NULL) {
        locked = trueblnr;
        f = fopen(path, "rb");
    }
    if (f == NULL) {
        if (!silentfail)
            MacMsg(kStrOpenFailTitle, kStrOpenFailMessage, falseblnr);
        return falseblnr;
    }

    Drives[d] = f;
    FRFRememberHostDrivePath(d, path);

#if IncludeSonyGetName || IncludeSonyNew
    {
        size_t n = strlen(path);
        DriveNames[d] = (char *)malloc(n + 1);
        if (DriveNames[d] != NULL)
            memcpy(DriveNames[d], path, n + 1);
    }
#endif

    fprintf(stderr,
        "%s V0.4.2d: BEFORE notify slot=%u mask=%08lx path=%s\n",
        AMIGA_PORT_TAG, (unsigned)d,
        (unsigned long)vSonyInsertedMask, path);

    DiskInsertNotify(d, locked);

    fprintf(stderr,
        "%s V0.4.2d: AFTER  notify slot=%u mask=%08lx path=%s\n",
        AMIGA_PORT_TAG, (unsigned)d,
        (unsigned long)vSonyInsertedMask, path);

    return trueblnr;
}

static blnr Sony_Insert1(char *path, blnr silentfail)
{
    blnr locked = falseblnr;
    tDrive already;
    FILE *f;
    if (path == NULL || path[0] == 0) return falseblnr;
    if (FRFDiskPathAlreadyInserted(path, &already)) {
        fprintf(stderr, "%s: duplicate disk suppressed: %s already occupies slot %u\n",
            AMIGA_PORT_TAG, path, (unsigned)already);
        return trueblnr;
    }
    f = gForceReadOnlyDisks ? NULL : fopen(path, "rb+");
    if (f == NULL) { locked = trueblnr; f = fopen(path, "rb"); }
    if (f == NULL) {
        fprintf(stderr, "%s: cannot open disk image: %s\n", AMIGA_PORT_TAG, path);
        if (!silentfail) MacMsg(kStrOpenFailTitle, kStrOpenFailMessage, falseblnr);
        return falseblnr;
    }
    return Sony_Insert0(f, locked, path);
}

#define Sony_Insert2(s) Sony_Insert1((s), trueblnr)

static blnr Sony_InsertIth(int i)
{
    char s[32];
    if (i <= 0 || i > 999 || !FirstFreeDisk(nullpr)) return falseblnr;
    sprintf(s, "disk%d.dsk", i);
    return Sony_Insert2(s);
}

static blnr FRF57JoinDrawerPath(char *dst, size_t cap,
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

static blnr LoadInitialImages(void)
{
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

            if (!Sony_InsertExactDisk0Slot(instancePath, (tDrive)slot, falseblnr))
                return falseblnr;
        }

        return trueblnr;
    }

    int slot;
    char diskPath[96];
    FILE *probe;

    fprintf(stderr,
        "%s V0.4.2e ACTIVE: per-slot disk path startup, NumDrives=%u explicit=%d\n",
        AMIGA_PORT_TAG, (unsigned)NumDrives, gDiskArgCount);

    /*
     * Explicit command-line images remain deterministic:
     * argv disk 0 -> virtual slot 0, argv disk 1 -> virtual slot 1, etc.
     */
    if (gDiskArgCount > 0) {
        for (slot = 0;
             slot < gDiskArgCount && slot < (int)NumDrives;
             ++slot)
        {
            fprintf(stderr,
                "%s V0.4.2e: explicit path='%s' -> slot %d\n",
                AMIGA_PORT_TAG, gDiskArgs[slot], slot);

            if (!Sony_InsertExactDisk0Slot(
                    gDiskArgs[slot], (tDrive)slot, falseblnr))
                return falseblnr;
        }

        FRFDumpHostDriveTable("V0.4.2e explicit");
        return trueblnr;
    }

    /*
     * Native Amiga program-directory convention:
     *
     *   disk0.dsk -> slot 0
     *   disk1.dsk -> slot 1
     *   disk2.dsk -> slot 2
     *
     * IMPORTANT: no `chosen` pointer is retained. The exact path passed to
     * the insert routine is the same concrete buffer that was just probed.
     */
    for (slot = 0; slot < (int)NumDrives; ++slot) {
        if (!FRF42eBuildDiskPath(
                diskPath, sizeof(diskPath), (unsigned)slot, falseblnr))
            return falseblnr;

        fprintf(stderr,
            "%s V0.4.2e: probe current slot=%d path='%s'\n",
            AMIGA_PORT_TAG, slot, diskPath);

        probe = fopen(diskPath, "rb");
        if (probe != NULL) {
            fclose(probe);

            fprintf(stderr,
                "%s V0.4.2e: FOUND current path='%s' -> EXACT slot %d\n",
                AMIGA_PORT_TAG, diskPath, slot);

            if (!Sony_InsertExactDisk0Slot(
                    diskPath, (tDrive)slot, falseblnr))
                return falseblnr;

            continue;
        }

        if (!FRF42eBuildDiskPath(
                diskPath, sizeof(diskPath), (unsigned)slot, trueblnr))
            return falseblnr;

        fprintf(stderr,
            "%s V0.4.2e: probe PROGDIR slot=%d path='%s'\n",
            AMIGA_PORT_TAG, slot, diskPath);

        probe = fopen(diskPath, "rb");
        if (probe != NULL) {
            fclose(probe);

            fprintf(stderr,
                "%s V0.4.2e: FOUND PROGDIR path='%s' -> EXACT slot %d\n",
                AMIGA_PORT_TAG, diskPath, slot);

            if (!Sony_InsertExactDisk0Slot(
                    diskPath, (tDrive)slot, falseblnr))
                return falseblnr;

            continue;
        }

        fprintf(stderr,
            "%s V0.4.2e: stop scan: numbered disk for slot %d absent\n",
            AMIGA_PORT_TAG, slot);
        break;
    }

    FRFDumpHostDriveTable("V0.4.2e numbered");
    return trueblnr;
}

static void EjectLastHostDisk(void)
{
    int i;
    for (i = (int)NumDrives - 1; i >= 0; --i) {
        if (vSonyIsInserted((tDrive)i)) {
            fprintf(stderr, "%s: host eject drive %d\n", AMIGA_PORT_TAG, i);
            (void)vSonyEject((tDrive)i);
            return;
        }
    }
    fprintf(stderr, "%s: no disk image is inserted\n", AMIGA_PORT_TAG);
}

#if IncludeSonyNew
static blnr WriteZero(FILE *f, ui5b L)
{
    ui3b z[2048];
    memset(z, 0, sizeof(z));
    while (L) {
        ui5b n = L > sizeof(z) ? sizeof(z) : L;
        if (fwrite(z, 1, n, f) != n) return falseblnr;
        L -= n;
    }
    return trueblnr;
}

static void MakeNewDisk(ui5b L, char *path)
{
    FILE *f = fopen(path, "wb+");
    if (f == NULL) { MacMsg(kStrOpenFailTitle, kStrOpenFailMessage, falseblnr); return; }
    if (!WriteZero(f, L)) {
        fclose(f); remove(path); return;
    }
    if (!Sony_Insert0(f, falseblnr, path)) remove(path);
}

static void MakeNewDiskAtDefault(ui5b L)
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
}
#endif

#if FRF_HAVE_ASL
static void JoinAmigaPath(char *dst, size_t cap, const char *drawer, const char *file)
{
    size_t n;
    if (cap == 0) return;
    dst[0] = 0;
    if (drawer != NULL) strncat(dst, drawer, cap - 1);
    n = strlen(dst);
    if (n != 0 && dst[n - 1] != ':' && dst[n - 1] != '/' && n + 1 < cap) {
        dst[n++] = '/'; dst[n] = 0;
    }
    if (file != NULL && n < cap - 1) strncat(dst, file, cap - n - 1);
}

static void RequestDiskImage(void)
{
    struct FileRequester *fr;
    char path[1024];
    if (AslBase == NULL) return;
    if (gNativeScreen != NULL) ScreenToBack(gNativeScreen);
    fr = (struct FileRequester *)AllocAslRequestTags(ASL_FileRequest,
        ASLFR_TitleText, (ULONG)"Mini vMac: Insert disk image",
        TAG_DONE);
    if (fr != NULL) {
        if (AslRequestTags(fr, TAG_DONE)) {
            JoinAmigaPath(path, sizeof(path), fr->fr_Drawer, fr->fr_File);
            if (path[0] != 0) {
                (void)Sony_Insert1(path, falseblnr);
                FRFDumpHostDriveTable("after F5 insert");
            }
        }
        FreeAslRequest(fr);
    }
    if (gNativeScreen != NULL) ScreenToFront(gNativeScreen);
}
#else
static void RequestDiskImage(void)
{
    fprintf(stderr, "%s: ASL requester support was not found at build time\n", AMIGA_PORT_TAG);
}
#endif

/* ------------------------------------------------------------------------- */
/* ROM                                                                       */
/* ------------------------------------------------------------------------- */

static tMacErr LoadMacRomFrom(char *path)
{
    FILE *f = fopen(path, "rb");
    size_t n;
    tMacErr err;
    if (f == NULL) return mnvm_fnfErr;
    n = fread(ROM, 1, kROM_Size, f);
    if (n != kROM_Size) {
        err = feof(f) ? mnvm_eofErr : mnvm_miscErr;
        if (feof(f)) MacMsgOverride(kStrShortROMTitle, kStrShortROMMessage);
        else MacMsgOverride(kStrNoReadROMTitle, kStrNoReadROMMessage);
    } else {
        err = ROM_IsValid();
    }
    fclose(f);
    return err;
}

/* FRF_V041_ROM_STATE_FIX
   V0.4 copied a valid ROM into ROM[] but never told Mini vMac's common
   host layer that the ROM was ready. WaitForRom() consequently waited
   forever after the RTG window had already opened. */
static blnr LoadMacRom(void)
{
    char *path = gRomPath != NULL ? gRomPath : (char *)RomFileName;
    tMacErr err;

    fprintf(stderr, "%s: ROM load begin: %s\n", AMIGA_PORT_TAG, path);
    err = LoadMacRomFrom(path);

    if (err != mnvm_noErr) {
        if (err == mnvm_fnfErr)
            fprintf(stderr, "%s: missing ROM: %s\n", AMIGA_PORT_TAG, path);
        else
            fprintf(stderr, "%s: ROM rejected/read failed: %s err=0x%04x\n",
                AMIGA_PORT_TAG, path, (unsigned)err);
        ROM_loaded = falseblnr;
        return falseblnr;
    }

    ROM_loaded = trueblnr;
    fprintf(stderr, "%s: ROM accepted; ROM_loaded=1\n", AMIGA_PORT_TAG);
    return trueblnr;
}

/* ------------------------------------------------------------------------- */
/* Video                                                                     */
/* ------------------------------------------------------------------------- */

static blnr CurSpeedStopped = trueblnr;

static UBYTE Color8(ui4r v)
{
    return (UBYTE)((v >> 8) & 0xff);
}

static void PutScaledPixel(UBYTE *row, ULONG x, UBYTE r, UBYTE g, UBYTE b)
{
    ULONG sx;
    UBYTE *p = row + x * (ULONG)gScale * 3UL;
    for (sx = 0; sx < (ULONG)gScale; ++sx) {
        *p++ = r; *p++ = g; *p++ = b;
    }
}

static void ConvertRTGSourceRow(ui4r y, UBYTE *row)
{
    ULONG x;

#if 0 != vMacScreenDepth
    if (!UseColorMode) {
#endif
        const ui3b *src = screencomparebuff + (ULONG)y * (ULONG)vMacScreenMonoByteWidth;
        for (x = 0; x < (ULONG)vMacScreenWidth; ++x) {
            ui3b by = src[x >> 3];
            int bit = 7 - (int)(x & 7);
            UBYTE v = (by & (1U << bit)) ? 0 : 255;
            PutScaledPixel(row, x, v, v, v);
        }
#if 0 != vMacScreenDepth
        return;
    }

#if vMacScreenDepth < 4
    {
        const ui3b *src = screencomparebuff + (ULONG)y * (ULONG)vMacScreenByteWidth;
        const ULONG ppb = 1UL << (3 - vMacScreenDepth);
        const ULONG mask = CLUT_size - 1;
        for (x = 0; x < (ULONG)vMacScreenWidth; ++x) {
            ui3b by = src[x / ppb];
            ULONG slot = x & (ppb - 1);
            ULONG shift = (ppb - 1 - slot) << vMacScreenDepth;
            ULONG idx = (by >> shift) & mask;
            PutScaledPixel(row, x,
                Color8(CLUT_reds[idx]), Color8(CLUT_greens[idx]), Color8(CLUT_blues[idx]));
        }
    }
#elif 4 == vMacScreenDepth
    {
        const ui3b *src = screencomparebuff + (ULONG)y * (ULONG)vMacScreenByteWidth;
        for (x = 0; x < (ULONG)vMacScreenWidth; ++x) {
            ULONG o = x * 2UL;
            UWORD p = (UWORD)(((UWORD)src[o] << 8) | src[o + 1]);
            UBYTE r = (UBYTE)(((p >> 10) & 31) * 255 / 31);
            UBYTE g = (UBYTE)(((p >> 5) & 31) * 255 / 31);
            UBYTE b = (UBYTE)((p & 31) * 255 / 31);
            PutScaledPixel(row, x, r, g, b);
        }
    }
#elif 5 == vMacScreenDepth
    {
        const ui3b *src = screencomparebuff + (ULONG)y * (ULONG)vMacScreenByteWidth;
        for (x = 0; x < (ULONG)vMacScreenWidth; ++x) {
            ULONG o = x * 4UL;
            PutScaledPixel(row, x, src[o + 1], src[o + 2], src[o + 3]);
        }
    }
#endif
#endif /* vMacScreenDepth != 0 */
}

static int gFRFLoggedFirstRTGPresent = 0;

static void PresentRTGRows(ui4r top, ui4r bottom)
{
    ui4r y;
    ULONG outRowBytes = gOutputW * 3UL;
    if (gRGB24 == NULL || gWin == NULL || bottom <= top) return;
    if (!gFRFLoggedFirstRTGPresent) {
        gFRFLoggedFirstRTGPresent = 1;
        fprintf(stderr, "%s: first RTG framebuffer present rows=%u..%u colorMode=%u depth=%u\n",
            AMIGA_PORT_TAG, (unsigned)top, (unsigned)bottom,
#if 0 != vMacScreenDepth
            (unsigned)UseColorMode,
#else
            0U,
#endif
            (unsigned)vMacScreenDepth);
    }
    for (y = top; y < bottom; ++y) {
        ULONG sy;
        UBYTE *first = gRGB24 + ((ULONG)y * (ULONG)gScale) * outRowBytes;
        ConvertRTGSourceRow(y, first);
        for (sy = 1; sy < (ULONG)gScale; ++sy)
            memcpy(first + sy * outRowBytes, first, outRowBytes);
    }
    (void)WritePixelArray((APTR)gRGB24,
        0, (UWORD)(top * gScale), (UWORD)outRowBytes,
        gWin->RPort,
        (UWORD)gDestX, (UWORD)(gDestY + top * gScale),
        (UWORD)gOutputW, (UWORD)((bottom - top) * gScale), RECTFMT_RGB);
}

static void UpdateNativePalette(void)
{
    int i;
    if (gNativeScreen == NULL) return;
#if 2 == vMacScreenDepth
    if (UseColorMode) {
        for (i = 0; i < 16; ++i) {
            SetRGB4(&gNativeScreen->ViewPort, (LONG)i,
                (ULONG)((CLUT_reds[i] >> 12) & 15),
                (ULONG)((CLUT_greens[i] >> 12) & 15),
                (ULONG)((CLUT_blues[i] >> 12) & 15));
        }
        return;
    }
#endif
    for (i = 0; i < 16; ++i)
        SetRGB4(&gNativeScreen->ViewPort, (LONG)i, (ULONG)i, (ULONG)i, (ULONG)i);
}

static void PresentNativeRows(ui4r top, ui4r bottom)
{
    struct BitMap *bm;
    ULONG dstBpr;
    ULONG dstByteX;
    ui4r y;
    int plane;

    if (gNativeScreen == NULL || gWin == NULL || bottom <= top) return;
    bm = gWin->RPort->BitMap;
    if (bm == NULL || (gDestX & 7) != 0) return;
    dstBpr = (ULONG)bm->BytesPerRow;
    dstByteX = (ULONG)gDestX >> 3;
    UpdateNativePalette();

#if 2 == vMacScreenDepth
    if (UseColorMode) {
        ULONG outBytes = ((ULONG)vMacScreenWidth + 7UL) >> 3;
        for (y = top; y < bottom; ++y) {
            const UBYTE *src = screencomparebuff + (ULONG)y * (ULONG)vMacScreenByteWidth;
            ULONG ob;
            for (ob = 0; ob < outBytes; ++ob) {
                UBYTE pv[4] = {0,0,0,0};
                ULONG pix;
                for (pix = 0; pix < 8; ++pix) {
                    ULONG x = ob * 8UL + pix;
                    ULONG idx = 0;
                    if (x < (ULONG)vMacScreenWidth) {
                        UBYTE b = src[x >> 1];
                        idx = (x & 1) ? (b & 15) : (b >> 4);
                    }
                    for (plane = 0; plane < 4; ++plane)
                        if (idx & (1UL << plane)) pv[plane] |= (UBYTE)(1U << (7 - pix));
                }
                for (plane = 0; plane < 4; ++plane) {
                    UBYTE *dp = (UBYTE *)bm->Planes[plane] +
                        ((ULONG)(gDestY + (LONG)y) * dstBpr) + dstByteX + ob;
                    *dp = pv[plane];
                }
            }
        }
        return;
    }
#endif

    {
        ULONG srcBpr = (ULONG)vMacScreenMonoByteWidth;
        for (y = top; y < bottom; ++y) {
            const UBYTE *sp = screencomparebuff + (ULONG)y * srcBpr;
            ULONG rowOffset = ((ULONG)(gDestY + (LONG)y) * dstBpr) + dstByteX;
            ULONG xb;
            for (plane = 0; plane < 4; ++plane) {
                UBYTE *dp = (UBYTE *)bm->Planes[plane] + rowOffset;
                for (xb = 0; xb < srcBpr; ++xb) dp[xb] = (UBYTE)~sp[xb];
            }
        }
    }
}

static void HaveChangedScreenBuff(ui4r top, ui4r left, ui4r bottom, ui4r right)
{
    (void)left; (void)right;
    if (!gVideoReady) return;
    if (gVideoMode == AMIGA_VIDEO_NATIVE16) PresentNativeRows(top, bottom);
    else PresentRTGRows(top, bottom);
}

static void MyDrawChangesAndClear(void)
{
    if (ScreenChangedBottom > ScreenChangedTop) {
        HaveChangedScreenBuff((ui4r)ScreenChangedTop, (ui4r)ScreenChangedLeft,
            (ui4r)ScreenChangedBottom, (ui4r)ScreenChangedRight);
        ScreenClearChanges();
    }
}

GLOBALOSGLUPROC DoneWithDrawingForTick(void)
{
    MyDrawChangesAndClear();
}

static int FitScaleForScreen(ULONG sw, ULONG sh, int bordered)
{
    ULONG availW = sw;
    ULONG availH = sh;
    int s;
    if (bordered) {
        if (availW > 32) availW -= 32;
        if (availH > 64) availH -= 64;
    }
    s = (int)(availW / (ULONG)vMacScreenWidth);
    if ((int)(availH / (ULONG)vMacScreenHeight) < s)
        s = (int)(availH / (ULONG)vMacScreenHeight);
    if (s < 1) s = 1;
    if (s > AMIGA_MAX_SCALE) s = AMIGA_MAX_SCALE;
    return s;
}

static blnr EnsureAslBase(void)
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
    if (gWin != NULL) {
        MouseHostWindowClosing();
        CloseWindow(gWin);
        gWin = NULL;
    }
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

    MouseHostWindowOpened();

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
}

static void NativeModeInfo(ULONG id)
{
    DisplayInfoHandle h;
    struct DisplayInfo di;
    struct DimensionInfo dm;
    LONG w = -1, hgt = -1;
    if (id == INVALID_ID) { fprintf(stderr, "%s: native ModeID INVALID\n", AMIGA_PORT_TAG); return; }
    h = FindDisplayInfo(id);
    if (h == NULL) { fprintf(stderr, "%s: native ModeID %08lx has no record\n", AMIGA_PORT_TAG, (unsigned long)id); return; }
    memset(&di, 0, sizeof(di)); memset(&dm, 0, sizeof(dm));
    GetDisplayInfoData(h, (UBYTE *)&di, sizeof(di), DTAG_DISP, 0);
    GetDisplayInfoData(h, (UBYTE *)&dm, sizeof(dm), DTAG_DIMS, 0);
    w = 1L + dm.Nominal.MaxX - dm.Nominal.MinX;
    hgt = 1L + dm.Nominal.MaxY - dm.Nominal.MinY;
    fprintf(stderr, "%s: native ModeID=%08lx nominal=%ldx%ld depth=%u unavailable=%04x%s%s%s\n",
        AMIGA_PORT_TAG, (unsigned long)id, w, hgt, (unsigned)dm.MaxDepth,
        (unsigned)di.NotAvailable,
        (di.PropertyFlags & DIPF_IS_PAL) ? " PAL" : "",
        (di.PropertyFlags & DIPF_IS_LACE) ? " LACE" : "",
        (di.PropertyFlags & DIPF_IS_FOREIGN) ? " FOREIGN" : "");
}

static blnr NativeModeUsable(ULONG id)
{
    DisplayInfoHandle h;
    struct DisplayInfo di;
    struct DimensionInfo dm;
    LONG w, hgt;
    if (id == INVALID_ID) return falseblnr;
    h = FindDisplayInfo(id); if (h == NULL) return falseblnr;
    memset(&di, 0, sizeof(di)); memset(&dm, 0, sizeof(dm));
    if (GetDisplayInfoData(h, (UBYTE *)&di, sizeof(di), DTAG_DISP, 0) <= 0) return falseblnr;
    if (GetDisplayInfoData(h, (UBYTE *)&dm, sizeof(dm), DTAG_DIMS, 0) <= 0) return falseblnr;
    w = 1L + dm.Nominal.MaxX - dm.Nominal.MinX;
    hgt = 1L + dm.Nominal.MaxY - dm.Nominal.MinY;
    return di.NotAvailable == 0 && (di.PropertyFlags & DIPF_IS_LACE) &&
           !(di.PropertyFlags & DIPF_IS_FOREIGN) && dm.MaxDepth >= 4 &&
           w >= AMIGA_NATIVE_W && hgt >= AMIGA_NATIVE_H;
}

static ULONG ResolveNativeMode(void)
{
    ULONG id = (ULONG)(PAL_MONITOR_ID | HIRESLACE_KEY);
    NativeModeInfo(id);
    if (NativeModeUsable(id)) return id;
    id = (ULONG)HIRESLACE_KEY;
    NativeModeInfo(id);
    if (NativeModeUsable(id)) return id;
    id = BestModeID(
        BIDTAG_NominalWidth, AMIGA_NATIVE_W,
        BIDTAG_NominalHeight, AMIGA_NATIVE_H,
        BIDTAG_DesiredWidth, AMIGA_NATIVE_W,
        BIDTAG_DesiredHeight, AMIGA_NATIVE_H,
        BIDTAG_Depth, AMIGA_NATIVE_DEPTH,
        BIDTAG_DIPFMustHave, DIPF_IS_LACE,
        BIDTAG_DIPFMustNotHave, DIPF_IS_DUALPF | DIPF_IS_HAM |
            DIPF_IS_EXTRAHALFBRITE | DIPF_IS_FOREIGN,
        TAG_END);
    NativeModeInfo(id);
    return NativeModeUsable(id) ? id : INVALID_ID;
}

static blnr Screen_InitNative16(void)
{
    ULONG mode;
#if !((0 == vMacScreenDepth) || (2 == vMacScreenDepth))
    fprintf(stderr, "%s: native16 supports guest depth 0 or 2; using RTG instead\n", AMIGA_PORT_TAG);
    return falseblnr;
#endif
    if (vMacScreenWidth > AMIGA_NATIVE_W || vMacScreenHeight > AMIGA_NATIVE_H) return falseblnr;
    gScale = 1;
    gOutputW = vMacScreenWidth; gOutputH = vMacScreenHeight;
    gDestX = (AMIGA_NATIVE_W - (LONG)vMacScreenWidth) / 2;
    gDestY = (AMIGA_NATIVE_H - (LONG)vMacScreenHeight) / 2;
    if (gDestX & 7) return falseblnr;

    mode = ResolveNativeMode();
    if (mode == INVALID_ID) return falseblnr;
    gNativeScreen = OpenScreenTags(NULL,
        SA_DisplayID, mode, SA_Width, AMIGA_NATIVE_W, SA_Height, AMIGA_NATIVE_H,
        SA_Depth, AMIGA_NATIVE_DEPTH, SA_Type, CUSTOMSCREEN,
        SA_Title, (ULONG)"Mini vMac Native16", SA_ShowTitle, FALSE, SA_Quiet, TRUE,
        TAG_DONE);
    if (gNativeScreen == NULL) {
        gNativeScreen = OpenScreenTags(NULL,
            SA_DisplayID, mode, SA_Depth, AMIGA_NATIVE_DEPTH, SA_Type, CUSTOMSCREEN,
            SA_Title, (ULONG)"Mini vMac Native16", SA_ShowTitle, FALSE, SA_Quiet, TRUE,
            TAG_DONE);
    }
    if (gNativeScreen == NULL) return falseblnr;
    if (gNativeScreen->Width < AMIGA_NATIVE_W || gNativeScreen->Height < AMIGA_NATIVE_H ||
        gNativeScreen->RastPort.BitMap->Depth < AMIGA_NATIVE_DEPTH) {
        CloseScreen(gNativeScreen); gNativeScreen = NULL;
        return falseblnr;
    }

    gWin = OpenWindowTags(NULL,
        WA_CustomScreen, (ULONG)gNativeScreen,
        WA_Left, 0, WA_Top, 0,
        WA_Width, (ULONG)gNativeScreen->Width, WA_Height, (ULONG)gNativeScreen->Height,
        WA_Borderless, TRUE, WA_Backdrop, TRUE, WA_Activate, TRUE,
        WA_RMBTrap, TRUE, WA_ReportMouse, TRUE, WA_SimpleRefresh, TRUE,
        WA_IDCMP, IDCMP_RAWKEY | IDCMP_MOUSEBUTTONS | IDCMP_MOUSEMOVE |
                  IDCMP_ACTIVEWINDOW | IDCMP_INACTIVEWINDOW,
        TAG_DONE);
    if (gWin == NULL) {
        CloseScreen(gNativeScreen); gNativeScreen = NULL;
        return falseblnr;
    }
    MouseHostWindowOpened();
    SetRast(gWin->RPort, 8);
    UpdateNativePalette();
    fprintf(stderr, "%s: native16 ACTIVE %ux%u depth=%u guest=%lux%lu at %ld,%ld\n",
        AMIGA_PORT_TAG, (unsigned)gNativeScreen->Width, (unsigned)gNativeScreen->Height,
        (unsigned)gNativeScreen->RastPort.BitMap->Depth,
        (unsigned long)vMacScreenWidth, (unsigned long)vMacScreenHeight, gDestX, gDestY);
    return trueblnr;
}

static blnr Screen_Init(void)
{
    IntuitionBase = (struct IntuitionBase *)OpenLibrary("intuition.library", 37);
    if (IntuitionBase == NULL) return falseblnr;
    GfxBase = (struct GfxBase *)OpenLibrary("graphics.library", 39);
    if (GfxBase == NULL) return falseblnr;

    if (gVideoMode == AMIGA_VIDEO_NATIVE16) {
        if (!Screen_InitNative16()) {
            fprintf(stderr, "%s: native16 unavailable/incompatible; falling back to RTG\n", AMIGA_PORT_TAG);
            gVideoMode = AMIGA_VIDEO_RTG;
        }
    }
    if (gVideoMode == AMIGA_VIDEO_RTG && !Screen_InitRTG()) return falseblnr;

#if 0 != vMacScreenDepth
    ColorModeWorks = trueblnr;
    ColorTransValid = falseblnr;
#endif
    gVideoReady = 1;
    ScreenChangedAll();
    return trueblnr;
}

static void Screen_UnInit(void)
{
    gVideoReady = 0;
    if (gVideoMode == AMIGA_VIDEO_RTG) CloseRTGSurface();
    else {
        if (gWin != NULL) { MouseHostWindowClosing(); CloseWindow(gWin); gWin = NULL; }
        if (gRGB24 != NULL) { FreeVec(gRGB24); gRGB24 = NULL; gRGB24Bytes = 0; }
    }
    if (gNativeScreen != NULL) { CloseScreen(gNativeScreen); gNativeScreen = NULL; }
    if (gRTGScreen != NULL) { CloseScreen(gRTGScreen); gRTGScreen = NULL; }
    if (gBlankPointer != NULL) { FreeVec(gBlankPointer); gBlankPointer = NULL; }
    gPointerHidden = 0;
    if (CyberGfxBase != NULL) { CloseLibrary(CyberGfxBase); CyberGfxBase = NULL; }
    if (GfxBase != NULL) { CloseLibrary((struct Library *)GfxBase); GfxBase = NULL; }
    if (IntuitionBase != NULL) { CloseLibrary((struct Library *)IntuitionBase); IntuitionBase = NULL; }
}

/* ------------------------------------------------------------------------- */
/* Input                                                                     */
/* ------------------------------------------------------------------------- */

static ui3r AmigaRawToMac(ULONG raw)
{
    switch (raw) {
        case 0x20: return MKC_A; case 0x35: return MKC_B; case 0x33: return MKC_C;
        case 0x22: return MKC_D; case 0x12: return MKC_E; case 0x23: return MKC_F;
        case 0x24: return MKC_G; case 0x25: return MKC_H; case 0x17: return MKC_I;
        case 0x26: return MKC_J; case 0x27: return MKC_K; case 0x28: return MKC_L;
        case 0x37: return MKC_M; case 0x36: return MKC_N; case 0x18: return MKC_O;
        case 0x19: return MKC_P; case 0x10: return MKC_Q; case 0x13: return MKC_R;
        case 0x21: return MKC_S; case 0x14: return MKC_T; case 0x16: return MKC_U;
        case 0x34: return MKC_V; case 0x11: return MKC_W; case 0x32: return MKC_X;
        case 0x15: return MKC_Y; case 0x31: return MKC_Z;
        case 0x01: return MKC_1; case 0x02: return MKC_2; case 0x03: return MKC_3;
        case 0x04: return MKC_4; case 0x05: return MKC_5; case 0x06: return MKC_6;
        case 0x07: return MKC_7; case 0x08: return MKC_8; case 0x09: return MKC_9;
        case 0x0A: return MKC_0;
        case 0x40: return MKC_Space; case 0x41: return MKC_BackSpace;
        case 0x42: return MKC_Tab; case 0x44: return MKC_Return; case 0x45: return MKC_Escape;
        case 0x4C: return MKC_Up; case 0x4D: return MKC_Down;
        case 0x4E: return MKC_Right; case 0x4F: return MKC_Left;
        case 0x0B: return MKC_Minus; case 0x0C: return MKC_Equal;
        case 0x38: return MKC_Comma; case 0x39: return MKC_Period; case 0x3A: return MKC_Slash;
        case 0x29: return MKC_SemiColon; case 0x2A: return MKC_SingleQuote;
        case 0x1A: return MKC_LeftBracket; case 0x1B: return MKC_RightBracket;
        case 0x0D: return MKC_BackSlash; case 0x00: return MKC_Grave;
        case 0x60: case 0x61: return MKC_Shift; case 0x62: return MKC_CapsLock;
        case 0x63: return MKC_Control; case 0x64: case 0x65: return MKC_Option;
        case 0x66: case 0x67: return MKC_Command;
        case 0x50: return MKC_F1; case 0x51: return MKC_F2; case 0x52: return MKC_F3;
        case 0x53: return MKC_F4; case 0x54: return MKC_F5; case 0x55: return MKC_F6;
        case 0x56: return MKC_F7; case 0x57: return MKC_F8; case 0x58: return MKC_F9;
        case 0x59: return MKC_F10;
        default: return MKC_None;
    }
}

static ULONG VMacIDCMPMask(void)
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
    UpdateHostWindowTitle();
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

static void UpdateHostWindowTitle(void)
{
    const char *name = gInstanceName;

    if (name != NULL && name[0] != 0) {
        if (gHostPaused || SpeedStopped)
            sprintf(gHostWindowTitle, "Mini vMac [%s] [PAUSED]", name);
        else
            sprintf(gHostWindowTitle, "Mini vMac [%s]", name);
    } else {
        if (gHostPaused || SpeedStopped)
            strcpy(gHostWindowTitle, "Mini vMac [PAUSED]");
        else
            strcpy(gHostWindowTitle, "Mini vMac - AmigaOS 68k");
    }

    if (gWin != NULL)
        SetWindowTitles(gWin, gHostWindowTitle, (STRPTR)-1);
}

static void ToggleSystemPause(void)
{
    gHostPaused = !gHostPaused;

    /* Immediately clear guest input state. CPU/audio suspension is applied
     * by WaitForNextTick(), which is the authoritative tick gate. */
    DisconnectKeyCodes(0);
    MyMouseButtonSet(falseblnr);
    if (gHostPaused && gMouseGrabbed)
        SetMouseGrabbed(0, "system paused");

    NeedWholeScreenDraw = trueblnr;
    UpdateHostWindowTitle();

    fprintf(stderr, "%s: host pause request=%s rawkey=P(0x19)%s%s\n",
        AMIGA_PORT_TAG,
        gHostPaused ? "PAUSE" : "RESUME",
        (gInstanceName != NULL && gInstanceName[0] != 0) ? " instance=" : "",
        (gInstanceName != NULL && gInstanceName[0] != 0) ? gInstanceName : "");
}

static blnr HostCommandChord(UWORD qual)
{
    return ((qual & IEQUALIFIER_CONTROL) != 0 &&
            (qual & IEQUALIFIER_LALT) != 0) ? trueblnr : falseblnr;
}

static void PollAmigaEvents(void)
{
    struct IntuiMessage *m;
    if (gWin == NULL) return;
    while ((m = (struct IntuiMessage *)GetMsg(gWin->UserPort)) != NULL) {
        ULONG cls = m->Class;
        UWORD code = m->Code;
        UWORD qual = m->Qualifier;
        WORD mx = m->MouseX;
        WORD my = m->MouseY;
        ReplyMsg((struct Message *)m);

        if (cls == IDCMP_CLOSEWINDOW) {
            ForceMacOff = trueblnr;
        } else if (cls == IDCMP_MOUSEBUTTONS) {
            if (code == SELECTDOWN) MyMouseButtonSet(trueblnr);
            else if (code == SELECTUP) MyMouseButtonSet(falseblnr);
        } else if (cls == IDCMP_MOUSEMOVE) {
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
        } else if (cls == IDCMP_RAWKEY) {
            blnr down = ((code & IECODE_UP_PREFIX) == 0) ? trueblnr : falseblnr;
            ULONG raw = code & ~IECODE_UP_PREFIX;
            ui3r key;
            if (qual & IEQUALIFIER_REPEAT) continue;
            if (HostCommandChord(qual)) {
                if (raw == 0x54) { if (down) RequestDiskImage(); continue; } /* F5 */
                if (raw == 0x55) { if (down) EjectLastHostDisk(); continue; } /* F6 */
                if (raw == 0x59) { if (down) ForceMacOff = trueblnr; continue; } /* F10 */
                if (raw == 0x16) { if (down) ToggleRTGFullscreen(); continue; } /* U */
                if (raw == 0x21) { if (down) ChooseRTGModeAndFullscreen(); continue; } /* S */
                if (raw == 0x24) { if (down) ToggleMouseGrab(); continue; } /* G */
                if (raw == 0x19 || AmigaRawToMac(raw) == MKC_P) {
                    if (down) ToggleSystemPause();
                    continue;
                } /* P */
            }
            key = AmigaRawToMac(raw);
            if (key != MKC_None) Keyboard_UpdateKeyMap2(key, down);
        } else if (cls == IDCMP_ACTIVEWINDOW) {
            UpdateVMacPointerVisibility((LONG)gWin->MouseX,
                (LONG)gWin->MouseY);
        } else if (cls == IDCMP_INACTIVEWINDOW) {
            DisconnectKeyCodes(0);
            MyMouseButtonSet(falseblnr);
            if (gMouseGrabbed) SetMouseGrabbed(0, "window inactive");
            else SetVMacPointerHidden(0);
        }
    }
}

static blnr Input_Init(void)
{
#if FRF_HAVE_ASL
    if (AslBase == NULL) AslBase = OpenLibrary("asl.library", 38);
    if (AslBase == NULL) fprintf(stderr, "%s: asl.library unavailable; host requesters disabled\n", AMIGA_PORT_TAG);
#endif
    InitKeyCodes();
    return trueblnr;
}

static void Input_UnInit(void)
{
#if FRF_HAVE_ASL
    if (AslBase != NULL) { CloseLibrary(AslBase); AslBase = NULL; }
#endif
}

/* ------------------------------------------------------------------------- */
/* Timer and Macintosh clock                                                 */
/* ------------------------------------------------------------------------- */

static struct MsgPort *gTimerPort = NULL;
static struct timerequest *gTimerRequest = NULL;
static uint64_t gEClockEpoch = 0;
static ULONG gEClockFrequency = 0;
static int gTimerRequestPending = 0;

static uint64_t EClockValue(const struct EClockVal *v)
{
    return ((uint64_t)v->ev_hi << 32) | (uint64_t)v->ev_lo;
}

static blnr NativeTimer_Init(void)
{
    struct EClockVal epoch;
    gTimerPort = CreateMsgPort(); if (gTimerPort == NULL) return falseblnr;
    gTimerRequest = (struct timerequest *)CreateIORequest(gTimerPort, sizeof(struct timerequest));
    if (gTimerRequest == NULL) return falseblnr;
    if (OpenDevice(TIMERNAME, UNIT_MICROHZ, (struct IORequest *)gTimerRequest, 0) != 0) return falseblnr;
    TimerBase = gTimerRequest->tr_node.io_Device;
    gEClockFrequency = ReadEClock(&epoch);
    gEClockEpoch = EClockValue(&epoch);
    return gEClockFrequency != 0 ? trueblnr : falseblnr;
}

static void TimerCancelPending(void)
{
    if (gTimerRequestPending && gTimerRequest != NULL) {
        if (!CheckIO((struct IORequest *)gTimerRequest)) AbortIO((struct IORequest *)gTimerRequest);
        WaitIO((struct IORequest *)gTimerRequest);
        gTimerRequestPending = 0;
    }
}

static void NativeTimer_UnInit(void)
{
    TimerCancelPending();
    if (gTimerRequest != NULL) {
        if (gTimerRequest->tr_node.io_Device != NULL) CloseDevice((struct IORequest *)gTimerRequest);
        DeleteIORequest((struct IORequest *)gTimerRequest); gTimerRequest = NULL;
    }
    if (gTimerPort != NULL) { DeleteMsgPort(gTimerPort); gTimerPort = NULL; }
    TimerBase = NULL; gEClockFrequency = 0; gEClockEpoch = 0;
}

static uint64_t NativeTimer_Microseconds(void)
{
    struct EClockVal now;
    uint64_t ticks;
    if (TimerBase == NULL || gEClockFrequency == 0) return 0;
    ReadEClock(&now);
    ticks = EClockValue(&now) - gEClockEpoch;
    return (ticks * UINT64_C(1000000)) / (uint64_t)gEClockFrequency;
}

static void WaitMicrosecondsOrEvent(ULONG us)
{
    ULONG mask = 0;
    ULONG sig;
    if (gTimerRequest == NULL || us == 0) return;
    gTimerRequest->tr_node.io_Command = TR_ADDREQUEST;
#if defined(__GNUC__) && (__GNUC__ >= 6)
    gTimerRequest->tr_time.tv_sec = us / 1000000UL;
#else
    gTimerRequest->tr_time.tv_secs = us / 1000000UL;
#endif
#if defined(__GNUC__) && (__GNUC__ >= 6)
    gTimerRequest->tr_time.tv_usec = us % 1000000UL;
#else
    gTimerRequest->tr_time.tv_micro = us % 1000000UL;
#endif
    SendIO((struct IORequest *)gTimerRequest);
    gTimerRequestPending = 1;
    mask |= 1UL << gTimerPort->mp_SigBit;
    if (gWin != NULL && gWin->UserPort != NULL) mask |= 1UL << gWin->UserPort->mp_SigBit;
    sig = Wait(mask);
    (void)sig;
    TimerCancelPending();
}

static ui5b TrueEmulatedTime = 0;
#include "DATE2SEC.h"
static time_t HostUnixStart;
static ui5b TimeDelta;
static ui5b NewMacDateInSeconds;
static ui5b LastTimeSec, LastTimeUsec;
static ui5b NextTimeSec, NextTimeUsec;

static void GetCurrentTicks(void)
{
    uint64_t us = NativeTimer_Microseconds();
    ui5b elapsedSec = (ui5b)(us / UINT64_C(1000000));
    LastTimeSec = elapsedSec;
    LastTimeUsec = (ui5b)(us % UINT64_C(1000000));
    NewMacDateInSeconds = (ui5b)(HostUnixStart + (time_t)elapsedSec) + TimeDelta;
}

static void IncrNextTime(void)
{
    NextTimeUsec += AMIGA_TICK_US;
    if (NextTimeUsec >= 1000000UL) { NextTimeUsec -= 1000000UL; ++NextTimeSec; }
}
static void InitNextTime(void) { NextTimeSec = LastTimeSec; NextTimeUsec = LastTimeUsec; IncrNextTime(); }
static void StartUpTimeAdjust(void) { GetCurrentTicks(); InitNextTime(); }
static si5b GetTimeDiff(void)
{
    return ((si5b)(LastTimeSec - NextTimeSec) * 1000000L) + (si5b)(LastTimeUsec - NextTimeUsec);
}
static void UpdateTrueEmulatedTime(void)
{
    si5b d;
    GetCurrentTicks(); d = GetTimeDiff();
    if (d >= 0) {
        if (d > (si5b)(16 * AMIGA_TICK_US)) { ++TrueEmulatedTime; InitNextTime(); }
        else do { ++TrueEmulatedTime; IncrNextTime(); d = GetTimeDiff(); } while (d >= 0);
    } else if (d < -(si5b)(16 * AMIGA_TICK_US)) InitNextTime();
}
static blnr CheckDateTime(void)
{
    if (CurMacDateInSeconds != NewMacDateInSeconds) { CurMacDateInSeconds = NewMacDateInSeconds; return trueblnr; }
    return falseblnr;
}
static blnr InitLocationDat(void)
{
    struct tm *s;
    HostUnixStart = time(NULL); s = localtime(&HostUnixStart); if (s == NULL) return falseblnr;
    TimeDelta = Date2MacSeconds(s->tm_sec, s->tm_min, s->tm_hour,
        s->tm_mday, 1 + s->tm_mon, 1900 + s->tm_year) - (ui5b)HostUnixStart;
    GetCurrentTicks(); CurMacDateInSeconds = NewMacDateInSeconds; return trueblnr;
}
GLOBALOSGLUFUNC blnr ExtraTimeNotOver(void)
{
    UpdateTrueEmulatedTime(); return TrueEmulatedTime == OnTrueTime;
}

/* ------------------------------------------------------------------------- */
/* AHI sound                                                                 */
/* ------------------------------------------------------------------------- */

#if MySoundEnabled
static tpSoundSamp TheSoundBuffer = nullpr;
static ui4b gSoundWritePos = 0;

#if FRF_HAVE_AHI
static struct MsgPort *gAHIPort = NULL;
static struct AHIRequest *gAHIReq[2] = {NULL, NULL};
static UBYTE *gAHIBuf[2] = {NULL, NULL};
static int gAHIPending[2] = {0,0};
static int gAHICurrent = 0;
static struct AHIRequest *gAHILast = NULL;
static int gAHIDeviceOpen = 0;
static int gAHIReady = 0;

static void AHIWaitOne(int i)
{
    if (gAHIPending[i] && gAHIReq[i] != NULL) {
        if (!CheckIO((struct IORequest *)gAHIReq[i])) WaitIO((struct IORequest *)gAHIReq[i]);
        else WaitIO((struct IORequest *)gAHIReq[i]);
        gAHIPending[i] = 0;
    }
}

static void AHICancelAll(void)
{
    int i;
    for (i = 0; i < 2; ++i) {
        if (gAHIPending[i] && gAHIReq[i] != NULL) {
            if (!CheckIO((struct IORequest *)gAHIReq[i])) AbortIO((struct IORequest *)gAHIReq[i]);
            WaitIO((struct IORequest *)gAHIReq[i]);
            gAHIPending[i] = 0;
        }
    }
    gAHILast = NULL;
}

static void AHISubmitBlock(tpSoundSamp src)
{
    ULONG i;
    int idx;
    struct AHIRequest *r;
    if (!gAHIReady || !gSoundWanted) return;
    idx = gAHICurrent;
    AHIWaitOne(idx);
#if 3 == kLn2SoundSampSz
    for (i = 0; i < SOUND_BLOCK_SAMPLES; ++i) gAHIBuf[idx][i] = ((UBYTE *)src)[i] ^ 0x80;
#elif 4 == kLn2SoundSampSz
    {
        UWORD *d = (UWORD *)gAHIBuf[idx];
        UWORD *s = (UWORD *)src;
        for (i = 0; i < SOUND_BLOCK_SAMPLES; ++i) d[i] = s[i] ^ 0x8000;
    }
#endif
    r = gAHIReq[idx];
    r->ahir_Std.io_Message.mn_Node.ln_Pri = 60;
    r->ahir_Std.io_Command = CMD_WRITE;
    r->ahir_Std.io_Data = gAHIBuf[idx];
#if 3 == kLn2SoundSampSz
    r->ahir_Std.io_Length = SOUND_BLOCK_SAMPLES;
    r->ahir_Type = AHIST_M8S;
#else
    r->ahir_Std.io_Length = SOUND_BLOCK_SAMPLES * 2UL;
    r->ahir_Type = AHIST_M16S;
#endif
    r->ahir_Std.io_Offset = 0;
    r->ahir_Frequency = SOUND_SAMPLERATE;
    r->ahir_Volume = 0x10000L;
    r->ahir_Position = 0x8000L;
    r->ahir_Link = gAHILast;
    SendIO((struct IORequest *)r);
    gAHIPending[idx] = 1;
    gAHILast = r;
    gAHICurrent ^= 1;
}
#endif

GLOBALOSGLUFUNC tpSoundSamp MySound_BeginWrite(ui4r n, ui4r *actL)
{
    ui4r space = SOUND_BLOCK_SAMPLES - gSoundWritePos;
    if (n > space) n = space;
    *actL = n;
    return TheSoundBuffer + gSoundWritePos;
}

GLOBALOSGLUPROC MySound_EndWrite(ui4r actL)
{
    gSoundWritePos += actL;
    if (gSoundWritePos >= SOUND_BLOCK_SAMPLES) {
#if FRF_HAVE_AHI
        AHISubmitBlock(TheSoundBuffer);
#endif
        gSoundWritePos = 0;
    }
}

static blnr MySound_Init(void)
{
    gSoundWritePos = 0;
#if FRF_HAVE_AHI
    if (!gSoundWanted) return trueblnr;
    gAHIPort = CreateMsgPort();
    if (gAHIPort == NULL) goto fail;
    gAHIReq[0] = (struct AHIRequest *)CreateIORequest(gAHIPort, sizeof(struct AHIRequest));
    if (gAHIReq[0] == NULL) goto fail;
    gAHIReq[0]->ahir_Version = 4;
    if (OpenDevice(AHINAME, 0, (struct IORequest *)gAHIReq[0], 0) != 0) goto fail;
    gAHIDeviceOpen = 1;
    gAHIReq[1] = (struct AHIRequest *)AllocVec(sizeof(struct AHIRequest), MEMF_PUBLIC | MEMF_CLEAR);
    if (gAHIReq[1] == NULL) goto fail;
    CopyMem(gAHIReq[0], gAHIReq[1], sizeof(struct AHIRequest));
#if 3 == kLn2SoundSampSz
    gAHIBuf[0] = (UBYTE *)AllocVec(SOUND_BLOCK_SAMPLES, MEMF_PUBLIC | MEMF_CLEAR);
    gAHIBuf[1] = (UBYTE *)AllocVec(SOUND_BLOCK_SAMPLES, MEMF_PUBLIC | MEMF_CLEAR);
#else
    gAHIBuf[0] = (UBYTE *)AllocVec(SOUND_BLOCK_SAMPLES * 2UL, MEMF_PUBLIC | MEMF_CLEAR);
    gAHIBuf[1] = (UBYTE *)AllocVec(SOUND_BLOCK_SAMPLES * 2UL, MEMF_PUBLIC | MEMF_CLEAR);
#endif
    if (gAHIBuf[0] == NULL || gAHIBuf[1] == NULL) goto fail;
    gAHICurrent = 0; gAHILast = NULL; gAHIPending[0] = gAHIPending[1] = 0;
    gAHIReady = 1;
    fprintf(stderr, "%s: AHI sound active: mono %lu Hz\n", AMIGA_PORT_TAG, (unsigned long)SOUND_SAMPLERATE);
    return trueblnr;
fail:
    fprintf(stderr, "%s: AHI unavailable; continuing silently\n", AMIGA_PORT_TAG);
    gAHIReady = 0;
    return trueblnr;
#else
    fprintf(stderr, "%s: AHI headers unavailable at build time; sound output disabled\n", AMIGA_PORT_TAG);
    return trueblnr;
#endif
}

static void MySound_Stop(void)
{
#if FRF_HAVE_AHI
    AHICancelAll();
#endif
}

static void MySound_UnInit(void)
{
#if FRF_HAVE_AHI
    AHICancelAll();
    if (gAHIDeviceOpen && gAHIReq[0] != NULL) {
        CloseDevice((struct IORequest *)gAHIReq[0]); gAHIDeviceOpen = 0;
    }
    if (gAHIReq[1] != NULL) { FreeVec(gAHIReq[1]); gAHIReq[1] = NULL; }
    if (gAHIReq[0] != NULL) { DeleteIORequest((struct IORequest *)gAHIReq[0]); gAHIReq[0] = NULL; }
    if (gAHIBuf[0] != NULL) { FreeVec(gAHIBuf[0]); gAHIBuf[0] = NULL; }
    if (gAHIBuf[1] != NULL) { FreeVec(gAHIBuf[1]); gAHIBuf[1] = NULL; }
    if (gAHIPort != NULL) { DeleteMsgPort(gAHIPort); gAHIPort = NULL; }
    gAHIReady = 0;
#endif
}

static void MySound_SecondNotify(void) { }
#endif /* MySoundEnabled */

/* ------------------------------------------------------------------------- */
/* Saved tasks / scheduler                                                   */
/* ------------------------------------------------------------------------- */

static void CheckSavedMacMsg(void)
{
    if (SavedBriefMsg != nullpr) {
        char brief[ClStrMaxLength + 1], longer[ClStrMaxLength + 1];
        NativeStrFromCStr(brief, SavedBriefMsg); NativeStrFromCStr(longer, SavedLongMsg);
        fprintf(stderr, "%s: %s\n%s\n", AMIGA_PORT_TAG, brief, longer);
        SavedBriefMsg = nullpr;
    }
}

static void LeaveSpeedStopped(void) { StartUpTimeAdjust(); }
static void EnterSpeedStopped(void)
{
#if MySoundEnabled
    MySound_Stop();
#endif
}

static void CheckForSavedTasks(void)
{
    if (MyEvtQNeedRecover) { MyEvtQNeedRecover = falseblnr; MyEvtQTryRecoverFromFull(); }
    if (RequestMacOff) {
        RequestMacOff = falseblnr;
        if (AnyDiskInserted()) MacMsgOverride(kStrQuitWarningTitle, kStrQuitWarningMessage);
        else ForceMacOff = trueblnr;
    }
    if (ForceMacOff) return;
    if (CurSpeedStopped != SpeedStopped) {
        CurSpeedStopped = !CurSpeedStopped;
        if (CurSpeedStopped) EnterSpeedStopped(); else LeaveSpeedStopped();
        UpdateHostWindowTitle();
    }
#if IncludeSonyNew
    if (vSonyNewDiskWanted) {
#if IncludeSonyNameNew
        if (vSonyNewDiskName != NotAPbuf) {
            ui3p p;
            if (MacRomanTextToNativePtr(vSonyNewDiskName, trueblnr, &p)) {
                MakeNewDisk(vSonyNewDiskSize, (char *)p); free(p);
            }
            PbufDispose(vSonyNewDiskName); vSonyNewDiskName = NotAPbuf;
        } else
#endif
        { MakeNewDiskAtDefault(vSonyNewDiskSize); }
        vSonyNewDiskWanted = falseblnr;
    }
#endif
    if ((SavedBriefMsg != nullpr) && !MacMsgDisplayed) MacMsgDisplayOn();
    if (NeedWholeScreenDraw) { NeedWholeScreenDraw = falseblnr; ScreenChangedAll(); }
#if NeedRequestIthDisk
    if (RequestIthDisk != 0) {
        fprintf(stderr,
            "%s V0.4.2d: ignoring legacy RequestIthDisk=%u; F5 is the supported live insert path\n",
            AMIGA_PORT_TAG, (unsigned)RequestIthDisk);
        RequestIthDisk = 0;
    }
#endif
}

GLOBALOSGLUPROC WaitForNextTick(void)
{
again:
    PollAmigaEvents();
    CheckForSavedTasks();
    if (ForceMacOff) return;

    /*
     * V0.5.8 hard pause gate.
     *
     * Every new emulation tick must cross WaitForNextTick(). While host
     * pause is active, service host events and redraws but never return
     * to ProgramMain for another Macintosh tick.
     */
    if (gHostPaused) {
        if (!gHostPauseApplied) {
            gHostPauseApplied = 1;
#if MySoundEnabled
            MySound_Stop();
#endif
            fprintf(stderr, "%s: HOST PAUSE ACTIVE%s%s\n",
                AMIGA_PORT_TAG,
                (gInstanceName != NULL && gInstanceName[0] != 0) ? " instance=" : "",
                (gInstanceName != NULL && gInstanceName[0] != 0) ? gInstanceName : "");
        }

        MyDrawChangesAndClear();

        if (gWin != NULL && gWin->UserPort != NULL)
            Wait(1UL << gWin->UserPort->mp_SigBit);
        else
            WaitMicrosecondsOrEvent(10000UL);

        goto again;
    }

    if (gHostPauseApplied) {
        /* Do not turn paused wall-clock time into emulation debt. */
        gHostPauseApplied = 0;
        StartUpTimeAdjust();
        OnTrueTime = TrueEmulatedTime;
        NeedWholeScreenDraw = trueblnr;
        UpdateHostWindowTitle();

        fprintf(stderr, "%s: HOST PAUSE RELEASED%s%s\n",
            AMIGA_PORT_TAG,
            (gInstanceName != NULL && gInstanceName[0] != 0) ? " instance=" : "",
            (gInstanceName != NULL && gInstanceName[0] != 0) ? gInstanceName : "");
    }

    /* Preserve upstream Mini vMac's independent SpeedStopped mechanism. */
    if (CurSpeedStopped) {
        MyDrawChangesAndClear();
        if (gWin != NULL && gWin->UserPort != NULL)
            Wait(1UL << gWin->UserPort->mp_SigBit);
        goto again;
    }
    if (ExtraTimeNotOver()) {
        si5b d = GetTimeDiff();
        if (d < -250) WaitMicrosecondsOrEvent((ULONG)(-d));
        goto again;
    }
    if (CheckDateTime()) {
#if MySoundEnabled
        MySound_SecondNotify();
#endif
#if EnableDemoMsg
        DemoModeSecondNotify();
#endif
    }
    OnTrueTime = TrueEmulatedTime;
}

/* ------------------------------------------------------------------------- */
/* Allocation / program entry                                                */
/* ------------------------------------------------------------------------- */

#include "PROGMAIN.h"

static void ReserveAllocAll(void)
{
#if dbglog_HAVE
    dbglog_ReserveAlloc();
#endif
    ReserveAllocOneBlock(&ROM, kROM_Size, 5, falseblnr);
    ReserveAllocOneBlock(&screencomparebuff, vMacScreenNumBytes, 5, trueblnr);
#if UseControlKeys
    ReserveAllocOneBlock(&CntrlDisplayBuff, vMacScreenNumBytes, 5, falseblnr);
#endif
#if MySoundEnabled
    ReserveAllocOneBlock((ui3p *)&TheSoundBuffer,
        SOUND_BLOCK_SAMPLES << (kLn2SoundSampSz - 3), 5, falseblnr);
#endif
    EmulationReserveAlloc();
}

static blnr AllocMyMemory(void)
{
    uimr n;
    ReserveAllocOffset = 0; ReserveAllocBigBlock = nullpr; ReserveAllocAll();
    n = ReserveAllocOffset;
    ReserveAllocBigBlock = (ui3p)calloc(1, n);
    if (ReserveAllocBigBlock == NULL) {
        MacMsg(kStrOutOfMemTitle, kStrOutOfMemMessage, trueblnr); return falseblnr;
    }
    ReserveAllocOffset = 0; ReserveAllocAll();
    return n == ReserveAllocOffset ? trueblnr : falseblnr;
}
static void UnallocMyMemory(void)
{
    if (ReserveAllocBigBlock != nullpr) free(ReserveAllocBigBlock);
    ReserveAllocBigBlock = nullpr;
}

static blnr InitOSGLU(void)
{
    InitDrives();
    if (!AllocMyMemory()) return falseblnr;
#if dbglog_HAVE
    if (!dbglog_open()) return falseblnr;
#endif
    if (!LoadMacRom()) return falseblnr;
    fprintf(stderr, "%s: boot stage ROM complete\n", AMIGA_PORT_TAG);
    if (!LoadInitialImages()) return falseblnr;
    fprintf(stderr, "%s: boot stage disk images complete\n", AMIGA_PORT_TAG);
    if (!NativeTimer_Init()) { fprintf(stderr, "%s: timer.device/EClock unavailable\n", AMIGA_PORT_TAG); return falseblnr; }
    fprintf(stderr, "%s: boot stage timer complete\n", AMIGA_PORT_TAG);
    if (!InitLocationDat()) return falseblnr;
#if MySoundEnabled
    if (!MySound_Init()) return falseblnr;
#endif
    fprintf(stderr, "%s: boot stage audio complete\n", AMIGA_PORT_TAG);
    if (!Screen_Init()) return falseblnr;
    fprintf(stderr, "%s: boot stage screen complete\n", AMIGA_PORT_TAG);
    if (!Input_Init()) return falseblnr;
    fprintf(stderr, "%s: boot stage input complete\n", AMIGA_PORT_TAG);
    fprintf(stderr, "%s: entering WaitForRom ROM_loaded=%u\n",
        AMIGA_PORT_TAG, (unsigned)ROM_loaded);
    if (!WaitForRom()) return falseblnr;
    fprintf(stderr, "%s: WaitForRom complete; emulator core ready\n", AMIGA_PORT_TAG);
    return trueblnr;
}

static void UnInitOSGLU(void)
{
    if (MacMsgDisplayed) MacMsgDisplayOff();
    Input_UnInit();
#if MySoundEnabled
    MySound_Stop(); MySound_UnInit();
#endif
    UnInitDrives();
#if IncludePbufs
    UnInitPbufs();
#endif
    Screen_UnInit();
    NativeTimer_UnInit();
#if dbglog_HAVE
    dbglog_close();
#endif
    UnallocMyMemory();
    CheckSavedMacMsg();
}

int main(int argc, char **argv)
{
    gArgc = argc; gArgv = argv;
    fprintf(stderr, "%s V0.4.2e ACTIVE starting; model=%s %lux%lu depth=%u\n",
        AMIGA_PORT_TAG, kAppVariationStr,
        (unsigned long)vMacScreenWidth, (unsigned long)vMacScreenHeight,
        (unsigned)vMacScreenDepth);
    if (!ScanCommandLine()) return 0;
    if (InitOSGLU()) {
        fprintf(stderr, "%s: entering ProgramMain\n", AMIGA_PORT_TAG);
        ProgramMain();
        fprintf(stderr, "%s: ProgramMain returned\n", AMIGA_PORT_TAG);
    }
    UnInitOSGLU();
    return 0;
}
