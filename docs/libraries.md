# Shared libraries (`.slib`)

A `.slib` is code that several programs share. It lies on the drive once, and a
program loads it when it calls one of its functions for the first time.

## Using one

Including its header is all it takes. Nothing is added to the build command:

```c
#include <slib/image.h>
#include <stdio.h>

int main(void) {
    const char* error;
    image_t* cat = image_load("0:/users/me/cat.jpg", &error);
    if (!cat) { puts(error); return 1; }
    printf("%d x %d\n", cat->width, cat->height);
    image_free(cat);
}
```

It works the same with `gcc`, `g++` and `msdk` on Minimal-OS and with `build.sh` on
a PC.

| Library | What it does | Header |
| --- | --- | --- |
| `image` | Opens PNG, JPEG, GIF, BMP and IMG pictures, resizes them, saves PNG, BMP and IMG | [`slib/image.h`](../include/slib/image.h) |
| `archive` | Reads and unpacks zip, tar, tar.gz and gz files, makes zip files, gzip in memory | [`slib/archive.h`](../include/slib/archive.h) |
| `json` | Reads and writes JSON | [`slib/json.h`](../include/slib/json.h) |
| `http` | Web requests and downloads, `http` and `https`, with redirects and gzip | [`slib/http.h`](../include/slib/http.h) |
| `config` | Keeps a program's settings in `0:/settings/NAME.conf` | [`slib/config.h`](../include/slib/config.h) |

Each header starts with an example and says what every function does. They are in
`0:/programs/libraries` on every Minimal-OS, also when the SDK was left out; the
headers come with the SDK.

Common to all five:

- `const char** error` can be `NULL`. When a call fails, it is set to a sentence
  that you can show to the user.
- What a library gives you is freed with the library's own function, such as
  `image_free()`. Don't use `free()`.

What they can't do: WebP pictures, saving JPEG, moving GIFs (you get the first
picture), encrypted zip files and zip files over 4 GB.

### When a library is missing

A call to a library that isn't there prints why and ends the program with code 127.
A program that can do without asks first:

```c
if (MOS_SLIB_READY(image)) show_picture();
else puts(mos_slib_error());        /* "the library image.slib is not on this drive" */
```

### By name, for plug-ins

```c
#include <slib.h>

mos_slib_t* plugin = mos_slib_open("0:/users/me/plugin.slib");
int (*start)(void) = plugin ? (int (*)(void))mos_slib_symbol(plugin, "start") : NULL;
if (start) start();
else puts(mos_slib_error());
```

A name without a folder is looked for in the program's working folder, then in
`0:/programs/libraries`. A library stays loaded until the program ends. It runs with
the program's rights, so only open those you trust.

## Making one

On Minimal-OS:

```sh
msdk new --slib greet
msdk --install greet
```

The first command makes a folder with `greet.h` and `greet.c` to change. The second
builds it, puts `greet.slib` into `0:/programs/libraries` and `greet.h` into
`0:/sdk/include/slib`. From then on every program can `#include <slib/greet.h>`.
`msdk --slib greet` only builds `greet.slib` in the working folder.

On a PC, `./build.sh --slib greet` does the same as `msdk --slib`.

The header names what programs may call, one line for each function:

```c
#include "slib.h"

int greet_count(const char* name);

MOS_SLIB_IMPORT(greet, greet_count);
```

- The first word is the library's name, which is also the file's. The build tells
  you when a function on such a line does not exist.
- Only the functions on these lines can be called from outside. Without any such line
  all functions that aren't `static` can, but only by name.
- Data can't be shared this way, only functions. Every program has its own copy of a
  library's variables.
- Put `extern "C"` around the functions, as `msdk new --slib` does, and C++ programs can
  use them too.

A library is made without the C library, with the SDK's own headers
([what they have](README.md)), so that it works in every program. It can use other
`.slib` libraries. C++ works without exceptions and the standard library.

Changing a function's arguments breaks programs that were built before. Add a new
function instead.

### What is in the file

`MINISLIB1` is a bundle like a `.run`: `library.elf`, `exports.txt` and the headers
under `include/`. `library.elf` is a normal ELF shared object with a dynamic section,
linked with [`slib.ld`](../slib.ld). [`include/slib.h`](../include/slib.h) checks it,
maps it with `mos_vm_*` calls, moves its addresses into place and makes its code
read-only; the kernel has no part in it. Libraries from an SDK before 2026-12-31 lack
the dynamic section and have to be built again.

`libraries/build.sh FOLDER` builds the five, and `libraries/tests/build.sh` tests them
on a PC; with `FUZZ=1` also with some hundred thousand damaged files each.
