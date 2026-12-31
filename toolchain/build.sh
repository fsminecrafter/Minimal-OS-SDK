#!/bin/bash
# Builds the C and C++ compiler that runs on Minimal-OS:
#   toolchain/build.sh [folder]      default: ~/.cache/minimal-os/toolchain
#
# It prints the folder whose contents belong at the root of a Minimal-OS drive
# (it has one folder in it, gcc). The same folder has cross/bin next to it:
# x86_64-minimalos-linux-musl-gcc and -g++, the compiler for doing it on a PC.
#
# The first run downloads about 130 MB of source code, checks it, and compiles
# GCC twice (once to run here, once to run on Minimal-OS): 15 to 40 minutes and
# 4 GB of disk space while it works. After that it is there, and only a change
# to the files in this folder makes it build again.
#
#   JOBS=4         how many compilers run at a time (default: all processors)
#   KEEP_WORK=1    keep the folder it compiled in
set -euo pipefail
# Started from another make, or with a compiler of your own choice set: none of
# that is meant for the builds below.
unset MAKEFLAGS MFLAGS MAKELEVEL MAKEOVERRIDES CC CXX CPP LD AR CFLAGS CXXFLAGS CPPFLAGS LDFLAGS

here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
cache=${1:-$HOME/.cache/minimal-os/toolchain}
jobs=${JOBS:-$(nproc)}
T=x86_64-minimalos-linux-musl

GCC=gcc-15.1.0 BINUTILS=binutils-2.45 GMP=gmp-6.3.0 MPFR=mpfr-4.2.1 MPC=mpc-1.3.1 MUSL=musl-1.2.5
GNU=${GNU_MIRROR:-https://ftp.gnu.org/gnu}
downloads="
$GNU/gcc/$GCC/$GCC.tar.xz e2b09ec21660f01fecffb715e0120265216943f038d0e48a9868713e54f06cea
$GNU/binutils/$BINUTILS.tar.xz c50c0e7f9cb188980e2cc97e4537626b1672441815587f1eab69d2a1bfbef5d2
$GNU/gmp/$GMP.tar.xz a3c2b80201b89e68616f4ad30bc66aee4927c3ce50e33929ca819d5c43538898
$GNU/mpfr/$MPFR.tar.xz 277807353a6726978996945af13e52829e3abd7a9a5b7fb2793894e18f1fcbb2
$GNU/mpc/$MPC.tar.gz ab642492f5cf882b74aa0cb730cd410a81edcdbec895183ce930e706c1c759b8
https://musl.libc.org/releases/$MUSL.tar.gz a9a118bbe84d8764da0ea0d28b3ab3fae8477fc7e4085d90102b8596fc7c75e4
"

say() { printf '[toolchain] %s\n' "$*" >&2; }
fail() { say "$*"; exit 1; }

# One result for each version of the files here.
id=$(cd "$here" && find . -type f ! -path './tests/*' ! -name '*.md' -print0 | LC_ALL=C sort -z | xargs -0 sha256sum | sha256sum | cut -c1-12)
out=$cache/$id
if [ -f "$out/done" ]; then echo "$out/root"; exit 0; fi

for tool in gcc g++ make m4 curl tar xz gzip python3 awk sha256sum; do
    command -v "$tool" >/dev/null || fail "please install '$tool' first (Debian, Ubuntu: apt install build-essential m4 curl xz-utils python3)"
done

mkdir -p "$cache/sources"
free=$(df -Pk "$cache" | awk 'NR == 2 { print int($4 / 1048576) }')
[ "$free" -ge 5 ] || fail "5 GB of free space are needed in $cache (there are $free)"

while read -r url sum; do
    [ -n "$url" ] || continue
    file=$cache/sources/$(basename "$url")
    if [ ! -f "$file" ]; then
        say "downloading $(basename "$url")"
        curl -fsSL --retry 3 -o "$file.part" "$url" || fail "could not download $url"
        mv "$file.part" "$file"
    fi
    echo "$sum  $file" | sha256sum --check --quiet - >&2 || fail "$file is not what it should be. Delete it and try again."
done <<< "$downloads"

work=$cache/work-$id.$$
log=$cache/build.log
mkdir -p "$work" "$out"
: > "$log"
finish() {
    local result=$?
    if [ "$result" -ne 0 ]; then say "failed; the end of $log:"; tail -n 25 "$log" >&2; fi
    if [ -z "${KEEP_WORK:-}" ]; then rm -rf -- "${work:?}"; fi
}
trap finish EXIT

started=$SECONDS
step() { say "$1 ($(( (SECONDS - started) / 60 )) min)"; }
run() { "$@" >> "$log" 2>&1; }

cd "$work"
step "unpacking"
for f in $GCC.tar.xz $BINUTILS.tar.xz $GMP.tar.xz $MPFR.tar.xz $MPC.tar.gz $MUSL.tar.gz; do tar xf "$cache/sources/$f"; done
ln -s "../$GMP" $GCC/gmp; ln -s "../$MPFR" $GCC/mpfr; ln -s "../$MPC" $GCC/mpc
python3 "$here/gcc.py" $GCC
bash "$here/musl.sh" $MUSL

cross=$out/cross sysroot=$out/sysroot native=$work/native
export PATH=$cross/bin:$PATH
build=$(gcc -dumpmachine)
common=(--disable-nls --disable-multilib --disable-shared)
gcc_options=(--enable-languages=c,c++ --enable-default-pie --enable-threads=posix --disable-lto --disable-plugin
    --disable-libsanitizer --disable-libgomp --disable-libatomic --disable-libquadmath --disable-libssp
    --disable-libvtv --disable-libitm --without-isl --without-zstd)

step "1 of 6: the assembler and linker for this PC"
mkdir b-binutils; cd b-binutils
run ../$BINUTILS/configure --target=$T --prefix="$cross" --with-sysroot="$sysroot" "${common[@]}" --disable-werror --disable-gdb --disable-gprofng
run make -j"$jobs" MAKEINFO=true; run make install MAKEINFO=true
cd ..

step "2 of 6: the compiler for this PC"
mkdir -p "$sysroot/usr/lib"
run make -C $MUSL ARCH=x86_64 prefix=/usr DESTDIR="$sysroot" install-headers
mkdir b-gcc; cd b-gcc
run ../$GCC/configure --target=$T --prefix="$cross" --with-sysroot="$sysroot" "${common[@]}" "${gcc_options[@]}"
run make -j"$jobs" all-gcc MAKEINFO=true; run make install-gcc MAKEINFO=true
run make -j"$jobs" all-target-libgcc; run make install-target-libgcc
cd ..

step "3 of 6: the C library"
cd $MUSL
run ./configure --target=$T --prefix=/usr --disable-shared --enable-wrapper=no CFLAGS="-O2 -fPIE" LIBCC=" "
run make -j"$jobs"; run make DESTDIR="$sysroot" install
cd ..

step "4 of 6: the C++ library"
cd b-gcc
run make -j"$jobs" all-target-libstdc++-v3; run make install-target-libstdc++-v3
cd ..

step "5 of 6: the assembler and linker for Minimal-OS"
mkdir n-binutils; cd n-binutils
run ../$BINUTILS/configure --build="$build" --host=$T --target=$T --prefix=/gcc "${common[@]}" --disable-werror \
    --disable-gdb --disable-gprofng --disable-gprof --disable-plugins --enable-host-pie CFLAGS=-O2 CXXFLAGS=-O2
run make -j"$jobs" MAKEINFO=true; run make DESTDIR="$native" install-strip MAKEINFO=true
cd ..

step "6 of 6: the compiler for Minimal-OS"
mkdir n-gcc; cd n-gcc
run ../$GCC/configure --build="$build" --host=$T --target=$T --prefix=/gcc --with-native-system-header-dir=/gcc/include \
    --with-local-prefix=/sdk "${common[@]}" "${gcc_options[@]}" --enable-host-pie --disable-bootstrap CFLAGS=-O2 CXXFLAGS=-O2
run make -j"$jobs" all-gcc MAKEINFO=true; run make DESTDIR="$native" install-strip-gcc MAKEINFO=true
cd ..

step "putting it together"
bash "$here/pack.sh" "$native/gcc" "$cross" "$sysroot" "$work/$GCC" "$work/$MUSL" "$out/root"
touch "$out/done"
step "done"
echo "$out/root"
