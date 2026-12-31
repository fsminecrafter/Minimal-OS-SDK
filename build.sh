#!/bin/sh
set -eu

usage() {
    echo "Usage: $0 [--slib] [--worker] [--main <source.c|source.cpp>] [--output <path>] [--icon <icon.bmp|icon.ico>] <source.c|source.cpp|folder>"
}

fail_usage() {
    usage >&2
    exit 2
}

SLIB=0
WORKER=0
MAIN_SOURCE=""
OUTPUT_PATH=""
ICON_PATH=""

while [ "$#" -gt 0 ]; do
    case "$1" in
        --slib)
            SLIB=1
            shift
            ;;
        --worker)
            WORKER=1
            shift
            ;;
        --main)
            [ "$#" -ge 2 ] || fail_usage
            MAIN_SOURCE=$2
            shift 2
            ;;
        --output)
            [ "$#" -ge 2 ] || fail_usage
            OUTPUT_PATH=$2
            shift 2
            ;;
        --icon)
            # The launcher icon (mosWM shows it): bundled as icon.bmp/.ico.
            [ "$#" -ge 2 ] || fail_usage
            ICON_PATH=$2
            shift 2
            ;;
        -h|--help)
            usage
            exit 0
            ;;
        *)
            [ -z "${SOURCE_ROOT:-}" ] || fail_usage
            SOURCE_ROOT=$1
            shift
            ;;
    esac
done

[ -n "${SOURCE_ROOT:-}" ] || fail_usage
if [ -n "$ICON_PATH" ]; then
    [ -f "$ICON_PATH" ] || { echo "Icon not found: $ICON_PATH" >&2; exit 1; }
    ICON_PATH=$(CDPATH= cd -- "$(dirname -- "$ICON_PATH")" && pwd)/$(basename -- "$ICON_PATH")
fi

SOURCE_WAS_DIR=0

if [ -d "$SOURCE_ROOT" ]; then
    SOURCE_WAS_DIR=1
    SOURCE_ROOT=$(CDPATH= cd -- "$SOURCE_ROOT" && pwd)

    if [ "$SLIB" -eq 0 ] && [ -z "$MAIN_SOURCE" ]; then
        for candidate in main.cpp main.c; do
            if [ -f "$SOURCE_ROOT/$candidate" ]; then
                MAIN_SOURCE="$candidate"
                break
            fi
        done
    fi

    if [ "$SLIB" -eq 0 ] && [ -z "$MAIN_SOURCE" ]; then
        echo "No main.cpp/main.c found; use --main <source>" >&2
        exit 2
    fi
else
    [ -f "$SOURCE_ROOT" ] || {
        echo "Source not found: $SOURCE_ROOT" >&2
        exit 1
    }

    SOURCE_FILE=$SOURCE_ROOT
    SOURCE_ROOT=$(CDPATH= cd -- "$(dirname -- "$SOURCE_ROOT")" && pwd)
    MAIN_SOURCE=$(basename -- "${MAIN_SOURCE:-$SOURCE_FILE}")
fi

if [ -n "$MAIN_SOURCE" ] && [ ! -f "$SOURCE_ROOT/$MAIN_SOURCE" ]; then
    echo "Main source not found: $SOURCE_ROOT/$MAIN_SOURCE" >&2
    exit 1
fi

if [ -n "$OUTPUT_PATH" ] && [ "${OUTPUT_PATH#/}" = "$OUTPUT_PATH" ]; then
    OUTPUT_PATH="$PWD/$OUTPUT_PATH"
fi

CRT_COMPILER=${CC:-gcc}
LINKER=${LD:-ld}

command -v "$CRT_COMPILER" >/dev/null 2>&1 || {
    echo "Compiler not found: $CRT_COMPILER (run ./install-toolchain.sh or set CC)" >&2
    exit 1
}

command -v "${CXX:-g++}" >/dev/null 2>&1 || {
    echo "Compiler not found: ${CXX:-g++} (run ./install-toolchain.sh or set CXX)" >&2
    exit 1
}

command -v "$LINKER" >/dev/null 2>&1 || {
    echo "Linker not found: $LINKER (run ./install-toolchain.sh or set LD)" >&2
    exit 1
}

SCRIPT_DIR=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)

PROGRAM_NAME=$(basename -- "$SOURCE_ROOT")
if [ "$SOURCE_WAS_DIR" -eq 0 ]; then
    PROGRAM_NAME=${MAIN_SOURCE%.*}
fi

if [ "$WORKER" -eq 1 ]; then
    [ "$PROGRAM_NAME" = "dlr" ] || {
        echo "--worker is only supported for programs/dlr" >&2
        exit 1
    }
    PROGRAM_NAME=dlrconnect
fi

# One directory per program: several builds may run at once (make -j).
BUILD_DIR="$SCRIPT_DIR/build/$PROGRAM_NAME"
CRT_OBJECT="$BUILD_DIR/crt0.o"
SLIB_CRT_OBJECT="$BUILD_DIR/slibcrt.o"
SLIB_CRT_OBJECT="$BUILD_DIR/slibcrt.o"
ELF="$BUILD_DIR/$PROGRAM_NAME.elf"
OUTPUT=${OUTPUT_PATH:-"$SCRIPT_DIR/$PROGRAM_NAME.$([ "$SLIB" -eq 1 ] && echo slib || echo run)"}

# The OS image packages install2 as 0:/programs. Keep the dlr build in that
# directory when the SDK is checked out alongside the kernel source tree.
if [ "$SLIB" -eq 0 ] && [ "$PROGRAM_NAME" = "dlr" ] &&
    [ -z "$OUTPUT_PATH" ] && [ -d "$SCRIPT_DIR/../src/resources/install2" ]; then
    OUTPUT="$SCRIPT_DIR/../src/resources/install2/dlr.run"
fi
if [ "$SLIB" -eq 0 ] && [ "$PROGRAM_NAME" = "dlrconnect" ] &&
    [ -z "$OUTPUT_PATH" ] && [ -d "$SCRIPT_DIR/../src/resources/install2" ]; then
    OUTPUT="$SCRIPT_DIR/../src/resources/install2/dlrconnect.run"
fi

mkdir -p "$BUILD_DIR"

COMMON_FLAGS="
    -Os
    -ffunction-sections
    -fdata-sections
    -ffreestanding
    -fno-builtin
    -fno-stack-protector
    -fno-asynchronous-unwind-tables
    -fno-unwind-tables
    -fPIE
"

# Generic target macro for anything built through the Minimal-OS SDK.
TARGET_FLAGS="-DMINIMALOS_TARGET"

# Library-local headers must come BEFORE SDK headers.
# This makes <openssl/...> resolve to the library's own compatibility
# headers, while <stdio.h>, <stdlib.h>, <string.h>, etc. still resolve
# to the SDK when the library does not provide them itself.
INCLUDE_FLAGS="-I$SCRIPT_DIR/include"

if [ -d "$SOURCE_ROOT/include" ]; then
    INCLUDE_FLAGS="-I$SOURCE_ROOT/include $INCLUDE_FLAGS"
fi

if [ -d "$SOURCE_ROOT/src" ]; then
    INCLUDE_FLAGS="-I$SOURCE_ROOT/src $INCLUDE_FLAGS"
fi

if [ -d "$SOURCE_ROOT/libraries/ttrend/include" ]; then
    INCLUDE_FLAGS="-I$SOURCE_ROOT/libraries/ttrend/include $INCLUDE_FLAGS"
fi

OBJECTS=""

if [ "$SLIB" -eq 0 ]; then
    "$CRT_COMPILER" \
        -std=gnu11 \
        $COMMON_FLAGS \
        $TARGET_FLAGS \
        -I"$SCRIPT_DIR/include" \
        -c "$SCRIPT_DIR/crt0.c" \
        -o "$CRT_OBJECT"

    OBJECTS="$CRT_OBJECT"
else
    # Code of a library is reached from other programs. MOS_SLIB_SELF turns
    # off the library's own import lines (slib.h) while it is built.
    COMMON_FLAGS="$(printf '%s' "$COMMON_FLAGS" | sed 's/-fPIE/-fPIC/') -DMOS_SLIB_SELF=$PROGRAM_NAME"

    # Shared libraries don't get crt0.c because crt0 contains _start()
    # and expects a main(). Instead they get just the freestanding
    # memory primitives needed by compiler-generated calls.
    "$CRT_COMPILER" \
        -std=gnu11 \
        $COMMON_FLAGS \
        $TARGET_FLAGS \
        -I"$SCRIPT_DIR/include" \
        -c "$SCRIPT_DIR/slibcrt.c" \
        -o "$SLIB_CRT_OBJECT"

    OBJECTS="$SLIB_CRT_OBJECT"
fi

if [ "$SOURCE_WAS_DIR" -eq 1 ]; then
    if [ "$SLIB" -eq 1 ] && [ -d "$SOURCE_ROOT/src" ]; then
        # A library with a src/ tree gets only its implementation sources.
        # Tests/examples must not become part of the library ELF.
        SOURCES=$(
            find "$SOURCE_ROOT/src" -type f \
                \( -name '*.c' -o -name '*.cpp' \) \
                -print | sort
        )
    else
        if [ "$WORKER" -eq 1 ]; then
            SOURCES=$(find "$SOURCE_ROOT" -type f \
                \( -name '*.c' -o -name '*.cpp' \) \
                ! -name 'main.c' \
                ! -path "$SOURCE_ROOT/tests/*" \
                ! -path "$SOURCE_ROOT/examples/*" \
                -print | sort)
        else
            SOURCES=$(find "$SOURCE_ROOT" -type f \
                \( -name '*.c' -o -name '*.cpp' \) \
                ! -name 'dlrconnect_main.c' \
                ! -path "$SOURCE_ROOT/tests/*" ! -path "$SOURCE_ROOT/*/tests/*" \
                ! -path "$SOURCE_ROOT/examples/*" ! -path "$SOURCE_ROOT/*/examples/*" \
                -print | sort)
        fi
    fi
else
    SOURCES=$SOURCE_FILE
fi

# A program folder may list folders whose sources it shares, one per line, relative to it, in a file
# named shared-sources (# comments). Their .c / .cpp files are compiled too, except main.c and *_main.c
# (their own programs' entry points). DeliverManager shares dlr's: a file added to programs/dlr is
# picked up without anything else to change.
if [ "$SOURCE_WAS_DIR" -eq 1 ] && [ -f "$SOURCE_ROOT/shared-sources" ]; then
    while IFS= read -r SHARED || [ -n "$SHARED" ]; do
        SHARED=${SHARED%%#*}
        SHARED=$(printf '%s' "$SHARED" | tr -d '[:space:]')
        [ -n "$SHARED" ] || continue
        SHARED_DIR="$SOURCE_ROOT/$SHARED"
        [ -d "$SHARED_DIR" ] || { echo "shared-sources: no folder $SHARED_DIR" >&2; exit 1; }
        SOURCES="$SOURCES
$(find "$SHARED_DIR" -maxdepth 1 -type f \( -name '*.c' -o -name '*.cpp' \) \
    ! -name 'main.c' ! -name '*_main.c' -print | sort)"
    done < "$SOURCE_ROOT/shared-sources"
fi

[ -n "$SOURCES" ] || {
    echo "No C/C++ sources found in $SOURCE_ROOT" >&2
    exit 1
}

for SOURCE in $SOURCES; do
    case "$SOURCE" in
        *.cpp)
            CURRENT_COMPILER=${CXX:-g++}
            CURRENT_FLAGS="
                -std=gnu++11
                -fno-exceptions
                -fno-rtti
                -fno-threadsafe-statics
            "
            ;;
        *)
            CURRENT_COMPILER=${CC:-gcc}
            CURRENT_FLAGS="-std=gnu11"
            ;;
    esac

    OBJECT="$BUILD_DIR/$(basename "${SOURCE%.*}").o"

    "$CURRENT_COMPILER" \
        $CURRENT_FLAGS \
        $COMMON_FLAGS \
        $TARGET_FLAGS \
        $INCLUDE_FLAGS \
        ${CFLAGS:-} \
        -c "$SOURCE" \
        -o "$OBJECT"

    OBJECTS="$OBJECTS $OBJECT"
done

if [ "$SLIB" -eq 1 ]; then
    EXPORTS="$BUILD_DIR/$PROGRAM_NAME.exports"
    NM=${NM:-nm}

    # A library of the SDK has its header in include/slib, others have
    # theirs in the library's folder.
    HEADER_ROOT="$SOURCE_ROOT"
    if [ -d "$SOURCE_ROOT/include" ]; then
        HEADER_ROOT="$SOURCE_ROOT/include"
    fi
    if [ "$SOURCE_ROOT" = "$SCRIPT_DIR/libraries/$PROGRAM_NAME" ] && [ -f "$SCRIPT_DIR/include/slib/$PROGRAM_NAME.h" ]; then
        HEADER_ROOT="$SCRIPT_DIR/include/slib"
        HEADERS="$HEADER_ROOT/$PROGRAM_NAME.h"
    else
        HEADERS=$(
            find "$HEADER_ROOT" -type f \
                \( -name '*.h' -o -name '*.hpp' \) \
                -print | sort
        )
    fi

    # What the library offers: the functions in the MOS_SLIB_IMPORT lines of
    # its headers. A library without such lines offers everything it has.
    IMPORTS=$(cat /dev/null $HEADERS | sed -n "s/^[[:space:]]*MOS_SLIB_IMPORT([[:space:]]*$PROGRAM_NAME[[:space:]]*,[[:space:]]*\([A-Za-z_0-9]*\).*/\1/p" | sort -u)
    VERSION_FLAGS=""
    if [ -n "$IMPORTS" ]; then
        { echo "{ global:"; for NAME in $IMPORTS; do echo "    $NAME;"; done; echo "  local: *; };"; } > "$BUILD_DIR/exports.map"
        VERSION_FLAGS="--version-script=$BUILD_DIR/exports.map"
    fi

    "$LINKER" \
        -shared -Bsymbolic -S -z defs --hash-style=sysv --gc-sections \
        -T "$SCRIPT_DIR/slib.ld" \
        $VERSION_FLAGS \
        ${LDFLAGS:-} \
        -o "$ELF" \
        $OBJECTS

    "$NM" -D --defined-only "$ELF" |
        awk '$2 != "A" && $3 != "" { sub(/@.*/, "", $3); print $3 }' |
        sort -u > "$EXPORTS"
    for NAME in $IMPORTS; do
        grep -qx "$NAME" "$EXPORTS" || {
            echo "$PROGRAM_NAME: its header has MOS_SLIB_IMPORT($PROGRAM_NAME, $NAME), but there is no such function" >&2
            exit 1
        }
    done

    python3 "$SCRIPT_DIR/tools/slibbundle.py" \
        "$ELF" \
        "$EXPORTS" \
        "$OUTPUT" \
        "$HEADER_ROOT" \
        $HEADERS

    echo "Built shared library $OUTPUT"
else
    "$LINKER" \
        -pie \
        --gc-sections \
        --no-dynamic-linker \
        -T "$SCRIPT_DIR/link.ld" \
        -e _start \
        ${LDFLAGS:-} \
        -o "$ELF" \
        $OBJECTS

    mkdir -p "$(dirname -- "$OUTPUT")"
    # A program folder's Resources/ (icon.bmp, fonts, ...) goes into the
    # bundle; runbundle.py picks it up from beside the ELF.
    rm -rf "$BUILD_DIR/Resources"
    if [ "$SOURCE_WAS_DIR" -eq 1 ] && [ -d "$SOURCE_ROOT/Resources" ]; then
        cp -R "$SOURCE_ROOT/Resources" "$BUILD_DIR/Resources"
    fi
    "$SCRIPT_DIR/mkrun.sh" "$ELF" "$OUTPUT" ${ICON_PATH:+"$ICON_PATH"}
    echo "Built $OUTPUT"
fi