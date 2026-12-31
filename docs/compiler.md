# Compiling on Minimal-OS

`gcc` and `g++` (GCC 15.1) run on Minimal-OS itself, with the whole C and C++
standard library. They are in `0:/gcc` on every drive set up from an ISO built
with `TOOLS=1`, the default. An ISO built with `SDK=1` has this SDK in `0:/sdk`
as well, and `msdk`.

## A program

In Terminal, in the folder of your program:

```
gcc hello.c -o hello
./hello
```

```c
#include <stdio.h>

int main(void) {
    char name[80];
    printf("Your name? ");
    fflush(stdout);
    if (fgets(name, sizeof name, stdin)) printf("Hello, %s", name);
    return 0;
}
```

What you type goes to the running program when you press Enter. Ctrl+D ends the
input, Ctrl+C stops the program. `g++` does the same for C++. The usual options
work: `-O2`, `-g`, `-Wall`, `-std=c++23`, `-c`, `-I`, `-l`.

## In Code

Code does the same without Terminal. Ctrl+Shift+N makes a project and F5 builds
and runs it. A folder with a `main.c` or `main.cpp` is built as a whole, any other
file with a `main()` on its own. Errors are underlined in the text, and F8 goes to
the next one. Code builds with `-Og`, which is about three times as fast as `-O2`;
"Optimise fully" in the menu next to Run turns `-O2` on for a finished program.

## A windowed app

With the SDK on the drive, its headers are found without any option:

```
gcc window.c -o window
```

`msdk` makes an app out of it that the desktop can show in the menu, with an
icon and files of its own:

| Command | What it does |
| --- | --- |
| `msdk new myapp` | A folder with a small windowed app to start from |
| `msdk myapp` | Builds the folder into `myapp.run` |
| `msdk hello.c` | Builds one file into `hello.run` |
| `msdk --run hello.c` | Builds it and starts it |
| `msdk --small hello.c` | Without the C library, as `build.sh` does on a PC |
| `msdk -o 0:/programs/myapp.run myapp` | Puts it where the menu looks |

A folder needs a `main.c` or `main.cpp`. Its other sources are compiled too, and
its `Resources` folder goes into the app; `Resources/icon.bmp` is the icon.
`msdk new --slib greet` and `msdk --install greet` make and install a shared library;
[Shared libraries](libraries.md) has the details, and the five that are there already.

## Two ways to build

| | `gcc`, `g++`, `msdk` on the OS | `build.sh` on a PC, `msdk --small` |
| --- | --- | --- |
| Library | musl and libstdc++, complete | The SDK's own small headers |
| `printf`, `malloc`, files, threads, exceptions | Everything the standard has | What the [SDK headers](README.md) have |
| Known by | `__minimalos__` and `__STDC_HOSTED__` are defined | `-ffreestanding` |

SDK headers such as `easyui.h`, `window.h`, `net.h` and `process.h` work in both.

## Paths

Programs see folders the Unix way: `/work/a.c` is `0:/work/a.c`, and `/2:/work/a.c`
is on drive 2. The Minimal-OS way, `2:/work/a.c`, works too.

## What is not there

`fork`, sockets (use [`net.h`](network.md)), links, file owners and modes, signals
from other programs, shared libraries, OpenMP, sanitizers and link-time
optimization. `posix_spawn`, `system` and `popen` start other programs; `system`
understands one command with quotes, `>` and `2>`, not a whole shell. There is no
`make` yet.
