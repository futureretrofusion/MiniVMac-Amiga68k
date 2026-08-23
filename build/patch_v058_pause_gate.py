# SPDX-License-Identifier: GPL-2.0-only
# Future Retro Fusion modifications/build tooling for Mini vMac.
# Changed: 2026-08-22.
# This file is distributed under GNU GPL version 2 only.

from pathlib import Path
import sys

p = Path(sys.argv[1])
s = p.read_text()

if 'FRF_V058_HOST_PAUSE_GATE' in s:
    raise SystemExit(0)

if 'FRF_V057_PAUSE_MULTI_INSTANCE' not in s:
    raise SystemExit('V0.5.7 pause/multi-instance baseline missing')

marker = '#define FRF_V057_PAUSE_MULTI_INSTANCE 1'
if marker not in s:
    raise SystemExit('V0.5.7 marker anchor missing')
s = s.replace(marker, marker + '\n#define FRF_V058_HOST_PAUSE_GATE 1', 1)

anchor = 'static char gHostWindowTitle[192];\n'
if anchor not in s:
    raise SystemExit('host-window-title globals anchor missing')
s = s.replace(anchor, anchor + r'''
/*
 * V0.5.8 authoritative host pause.
 *
 * V0.5.7 toggled the core SpeedStopped flag and relied on the existing
 * scheduler state transition to observe it. The Amiga host pause now has
 * its own state and is enforced directly in WaitForNextTick().
 */
static int gHostPaused = 0;
static int gHostPauseApplied = 0;
''', 1)

old = '''        } else if (0 == strcmp(a, "--paused")) {
            SpeedStopped = trueblnr;
'''
new = '''        } else if (0 == strcmp(a, "--paused")) {
            gHostPaused = 1;
'''
if old not in s:
    raise SystemExit('--paused V0.5.7 branch not found')
s = s.replace(old, new, 1)

s = s.replace('''        if (SpeedStopped)
            sprintf(gHostWindowTitle, "Mini vMac [%s] [PAUSED]", name);
''', '''        if (gHostPaused || SpeedStopped)
            sprintf(gHostWindowTitle, "Mini vMac [%s] [PAUSED]", name);
''', 1)
s = s.replace('''        if (SpeedStopped)
            strcpy(gHostWindowTitle, "Mini vMac [PAUSED]");
''', '''        if (gHostPaused || SpeedStopped)
            strcpy(gHostWindowTitle, "Mini vMac [PAUSED]");
''', 1)

old_toggle = r'''static void ToggleSystemPause(void)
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
new_toggle = r'''static void ToggleSystemPause(void)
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
'''
if old_toggle not in s:
    raise SystemExit('V0.5.7 ToggleSystemPause body not found')
s = s.replace(old_toggle, new_toggle, 1)

old_p = '''                if (raw == 0x19) { if (down) ToggleSystemPause(); continue; } /* P */
'''
new_p = '''                if (raw == 0x19 || AmigaRawToMac(raw) == MKC_P) {
                    if (down) ToggleSystemPause();
                    continue;
                } /* P */
'''
if old_p not in s:
    raise SystemExit('Ctrl+LAlt+P host-key branch not found')
s = s.replace(old_p, new_p, 1)

old_speed = '''    if (CurSpeedStopped != SpeedStopped) {
        CurSpeedStopped = !CurSpeedStopped;
        if (CurSpeedStopped) EnterSpeedStopped(); else LeaveSpeedStopped();
    }
'''
new_speed = '''    if (CurSpeedStopped != SpeedStopped) {
        CurSpeedStopped = !CurSpeedStopped;
        if (CurSpeedStopped) EnterSpeedStopped(); else LeaveSpeedStopped();
        UpdateHostWindowTitle();
    }
'''
if old_speed not in s:
    raise SystemExit('stock SpeedStopped transition anchor missing')
s = s.replace(old_speed, new_speed, 1)

old_wait = r'''GLOBALOSGLUPROC WaitForNextTick(void)
{
again:
    PollAmigaEvents();
    CheckForSavedTasks();
    if (ForceMacOff) return;
    if (CurSpeedStopped) {
        MyDrawChangesAndClear();
        if (gWin != NULL && gWin->UserPort != NULL) Wait(1UL << gWin->UserPort->mp_SigBit);
        goto again;
    }
'''
new_wait = r'''GLOBALOSGLUPROC WaitForNextTick(void)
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
'''
if old_wait not in s:
    raise SystemExit('WaitForNextTick V0.5.7 anchor not found')
s = s.replace(old_wait, new_wait, 1)

p.write_text(s)
