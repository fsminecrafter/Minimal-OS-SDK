# The compiler for Minimal-OS

GCC 15.1 (C and C++), binutils 2.45 and the musl 1.2.5 C library, built so that
they run on Minimal-OS and make programs for it. On the OS they are in `0:/gcc`.

| File | What it does |
| --- | --- |
| `build.sh` | Downloads the sources, builds everything, and prints the folder to put on a drive |
| `gcc.py` | The changes to GCC: programs see `__minimalos__`, and every program is a static PIE |
| `musl.sh`, `musl/` | The changes to musl: what a Linux system call does there is done with Minimal-OS's own (`musl/src/minimalos`) |
| `pack.sh` | Picks what a drive needs out of the result |
| `tests/` | Programs that check the C and C++ libraries on the OS |

`make` in the Minimal-OS repository runs `build.sh` for you. The result is kept
in `~/.cache/minimal-os/toolchain`.

## On Minimal-OS

```
gcc hello.c -o hello        a program; start it with ./hello
g++ -O2 main.cpp -o tool    C++, with the whole standard library
```

The SDK's headers are found without any option when the SDK is on the drive
(`0:/sdk`), so `gcc window.c -o window` with `#include "easyui.h"` makes a
windowed app. `msdk` (in the SDK) packs one as a `.run` file with an icon.

Paths: `/work/a.c` is `0:/work/a.c`; `/2:/work/a.c` is on drive 2. `2:/work/a.c`
works as well.

## On a PC

`build.sh` also makes `cross/bin/x86_64-minimalos-linux-musl-gcc` and `-g++`,
which build the same programs on Linux.

## What programs can and can't do

There: files and folders, memory, threads, clocks, starting programs
(`posix_spawn`, `system`, `popen`, `exec`), pipes to and from them, reading typed
input, `math.h`, locales, all of the C++ library that needs no network.

Not there: `fork`, sockets (use the SDK's `net.h`), links, file owners and
modes, signals from outside (`raise` and `abort` work), shared libraries and
`dlopen`, OpenMP, sanitizers, link-time optimization. `system("...")` understands
one command with quotes, `>` and `2>`, not a whole shell.

## Licences

GCC and binutils: GPL 3 or later (`share/COPYING3`), with the runtime library
exception for what ends up in your own programs (`share/COPYING.RUNTIME`). musl:
MIT (`share/COPYRIGHT.musl`). The sources are the unchanged releases that
`build.sh` names, plus the files in this folder.
