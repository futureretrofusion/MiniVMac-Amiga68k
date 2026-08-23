# AmigaOS 68k modifications

V0.5.20 keeps the verified V0.5.19 Mini vMac emulator core unchanged and
adds the `MiniVMacShared` host-side shared-folder bridge.

Core functionality retained from V0.5.19 includes:

- AmigaOS 68k host glue and native application startup
- CyberGraphX/P96 RTG display handling
- native planar/PAL display path
- ASL screen-mode requester integration
- RTG fullscreen/windowed switching
- keyboard and mouse event mapping
- explicit mouse capture/release
- AHI audio
- timer.device / EClock timing
- numbered raw disk images and per-slot host paths
- mounted-mask acknowledgement for guest disk state
- multi-instance and instance-directory support
- read-only disk mode
- hard host pause/resume gate
- GCC6/current NDK timeval compatibility
- host hotkeys implemented as Ctrl + Left Alt chords
- 68060 + 68881 build profile

V0.5.20 adds:

- `MiniVMacShared` launch wrapper
- `--shared <AmigaDOS drawer>` selection
- `--shared-name <Mac disk name>`
- conversion/synchronization through a writable HFS volume
- clean-exit synchronization back to AmigaDOS
- host-side change/conflict protection
- crash recovery from the retained HFS state
- metadata/resource-fork sidecar handling when provided by the bridge package

This is a synchronized bridge, not a live passthrough filesystem. Runtime HFS
images and user data are explicitly excluded from the repository and release.
