#!/bin/bash
# The last step of build.sh: takes what a Minimal-OS drive needs out of what was
# installed, and leaves out manuals, copies under second names, and parts that
# only work with things Minimal-OS does not have.
#   pack.sh <native gcc folder> <cross folder> <sysroot> <gcc source> <musl source> <output folder>
set -euo pipefail
native=$1 cross=$2 sysroot=$3 gcc_source=$4 musl_source=$5 root=$6
here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
T=x86_64-minimalos-linux-musl
strip=$cross/bin/$T-strip
v=$(ls "$native/libexec/gcc/$T")

g=$root/gcc
mkdir -p "$g/bin" "$g/lib/gcc/$T/$v" "$g/libexec/gcc/$T/$v" "$g/share"

for f in gcc g++ cpp ar as ld nm objcopy objdump ranlib readelf size strings strip addr2line c++filt; do
    cp "$native/bin/$f" "$g/bin/$f"
done
cp "$native/bin/gcc" "$g/bin/cc"
cp "$native/bin/g++" "$g/bin/c++"
for f in cc1 cc1plus collect2; do cp "$native/libexec/gcc/$T/$v/$f" "$g/libexec/gcc/$T/$v/$f"; done

# The headers of the C library, then the C++ library's, then GCC's own.
cp -R "$sysroot/usr/include" "$g/include"
cp -R "$cross/$T/include/c++" "$g/include/c++"
cp -R "$native/lib/gcc/$T/$v/include" "$g/lib/gcc/$T/$v/include"

cp "$sysroot"/usr/lib/*.a "$sysroot"/usr/lib/*.o "$g/lib/"
for f in libstdc++.a libstdc++exp.a libsupc++.a; do
    cp "$(find "$cross/$T" -name "$f" | head -n 1)" "$g/lib/$f"
done
cp "$cross/lib/gcc/$T/$v"/*.a "$cross/lib/gcc/$T/$v"/*.o "$g/lib/gcc/$T/$v/"
"$strip" --strip-debug "$g"/lib/*.a "$g/lib/gcc/$T/$v"/*.a "$g/lib/gcc/$T/$v"/*.o

cp "$gcc_source/COPYING3" "$g/share/COPYING3"
cp "$gcc_source/COPYING.RUNTIME" "$g/share/COPYING.RUNTIME"
cp "$musl_source/COPYRIGHT" "$g/share/COPYRIGHT.musl"
cp "$here/README.md" "$g/share/README.md"
