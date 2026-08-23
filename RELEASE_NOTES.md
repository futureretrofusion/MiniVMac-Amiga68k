# V0.5.20

V0.5.20 keeps the verified V0.5.19 Mini vMac AmigaOS 68k emulator core and
adds `MiniVMacShared`, a synchronized AmigaDOS-folder ↔ HFS hard-drive bridge. The emulator core is the proven V0.5.19 build; the bridge is the new V0.5.20 component.

The Macintosh can see a normal writable HFS volume backed by a selected local
Amiga drawer. On clean exit the bridge synchronizes changes back. Conflict
protection prevents silent overwrite if the Amiga-side drawer changed while
mounted, and retained HFS state can be used for recovery after an abnormal
exit.

Verified core build chain:

```text
m68k-amigaos-gcc (GCC) 6.5.0b 20260807212032
GNU assembler (GNU Binutils) 2.39.0.241223-114644
```

Release assets:

- MiniVMacPlusAmiga68k (verified V0.5.19 core)
- MiniVMacII16Amiga68k (verified V0.5.19 core)
- MiniVMacII256Amiga68k (verified V0.5.19 core)
- MiniVMacShared (V0.5.20 shared-folder bridge)
- exact V0.5.20 source archive generated from the release commit

No ROM, Mac OS image, Kickstart image, user disk image, or runtime `.hfv` is
included.
