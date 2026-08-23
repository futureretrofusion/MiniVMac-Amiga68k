#!/usr/bin/env python3
"""Patch project-local hfsutils libhfs for AmigaOS/libnix.

Only disables the POSIX advisory fcntl record lock on Amiga. MiniVMacShared
owns the image lifecycle and provides a sibling drawer lock.
"""
from pathlib import Path
import sys

if len(sys.argv) != 2:
    raise SystemExit("usage: patch_hfsutils_amiga.py /path/to/libhfs/os/unix.c")

p = Path(sys.argv[1])
s = p.read_text()
marker = "FRF_AMIGA_NO_FCNTL_MEDIA_LOCK"

if marker in s:
    print("hfsutils Amiga lock patch already present")
    raise SystemExit(0)

old_decl = "  int fd;\n  struct flock lock;\n"
new_decl = (
    "  int fd;\n"
    "/* FRF_AMIGA_NO_FCNTL_MEDIA_LOCK */\n"
    "# if !defined(__AMIGA__) && !defined(AMIGA)\n"
    "  struct flock lock;\n"
    "# endif\n"
)

if old_decl not in s:
    raise SystemExit("declaration anchor not found")
s = s.replace(old_decl, new_decl, 1)

old_lock = (
    "  /* lock descriptor against concurrent access */\n\n"
    "  lock.l_type   = (mode == O_RDONLY) ? F_RDLCK : F_WRLCK;\n"
    "  lock.l_start  = 0;\n"
    "  lock.l_whence = SEEK_SET;\n"
    "  lock.l_len    = 0;\n\n"
    "  if (fcntl(fd, F_SETLK, &lock) == -1 &&\n"
    "      (errno == EACCES || errno == EAGAIN))\n"
    "    ERROR(EAGAIN, \"unable to obtain lock for medium\");\n"
)

new_lock = (
    "  /* MiniVMacShared serializes Amiga access with a sibling lock. */\n"
    "# if !defined(__AMIGA__) && !defined(AMIGA)\n"
    "  lock.l_type   = (mode == O_RDONLY) ? F_RDLCK : F_WRLCK;\n"
    "  lock.l_start  = 0;\n"
    "  lock.l_whence = SEEK_SET;\n"
    "  lock.l_len    = 0;\n\n"
    "  if (fcntl(fd, F_SETLK, &lock) == -1 &&\n"
    "      (errno == EACCES || errno == EAGAIN))\n"
    "    ERROR(EAGAIN, \"unable to obtain lock for medium\");\n"
    "# endif\n"
)

if old_lock not in s:
    raise SystemExit("lock block anchor not found")

p.write_text(s.replace(old_lock, new_lock, 1))
print("Applied project-local Amiga libhfs lock patch")
