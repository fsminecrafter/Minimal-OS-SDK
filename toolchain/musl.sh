#!/bin/bash
# Puts the Minimal-OS layer into a musl source folder:
#   musl.sh <musl source folder>
# The folder can then be configured and built as usual (--disable-shared).
set -e
here=$(cd "$(dirname "$0")" && pwd)
cd "$1"
[ -f src/internal/syscall.h ] && grep -q '^1\.2\.5$' VERSION || { echo "musl.sh: this needs musl 1.2.5" >&2; exit 1; }
cp "$here"/musl/arch/x86_64/*.h arch/x86_64/
# What these do with raw Linux system calls, src/minimalos does.
rm -f src/thread/x86_64/{__set_thread_area,clone,__unmapself,syscall_cp}.s \
      src/thread/{__set_thread_area,clone,__unmapself,syscall_cp}.c \
      src/process/x86_64/vfork.s src/signal/x86_64/restore.s \
      src/process/{posix_spawn,posix_spawnp,execve,execvp,fork,_Fork,vfork}.c
mkdir -p src/minimalos
cp "$here"/musl/src/minimalos/* src/minimalos/
# The kernel relocates every program itself: there is one way to start.
echo '#include "Scrt1.c"' > crt/rcrt1.c
