# V0.5.20 Amiga test plan

Use a disposable drawer first:

```text
Work:MiniVMac/SharedTest
```

Place two harmless files in it.

Run:

```text
MiniVMacShared \
  --emulator PROGDIR:MiniVMacII256Amiga68k.V0_5_19_060FPU_RTGFullscreen_MouseGrab_PauseGate_GAS239 \
  --shared Work:MiniVMac/SharedTest \
  --shared-name AMIGA \
  -- \
  --screenmode
```

Verify:

1. normal boot disk still mounts;
2. a second Finder disk named `AMIGA` appears;
3. the two Amiga files are visible;
4. create a folder named `MacCreated`;
5. create a small file inside it;
6. rename one imported file;
7. delete the other imported file;
8. quit Mini vMac normally;
9. launcher prints `shared volume synchronization complete`;
10. the Amiga drawer reflects the create/rename/delete operations.

Then test recovery:

1. launch again;
2. create another file in `AMIGA`;
3. terminate Mini vMac abnormally;
4. verify the original host drawer was not overwritten;
5. run:

```text
MiniVMacShared --shared Work:MiniVMac/SharedTest --recover
```

A separate `SharedTest.recovered-<timestamp>` drawer should be produced.

Only after both clean synchronization and recovery pass should this become the
GitHub V0.5.20 release.
