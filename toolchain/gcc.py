#!/usr/bin/env python3
"""Changes GCC's source for Minimal-OS: gcc.py <gcc source folder>

The target is x86_64-minimalos-linux-musl. The last part of the name makes every
configure script pick the settings for musl; what differs from Linux is here:
 - programs see __minimalos__, not __linux__
 - every program is a static PIE: the kernel's loader places and relocates it,
   there is no dynamic linker, and -static or -no-pie change nothing
"""
import sys, pathlib

root = pathlib.Path(sys.argv[1]) / "gcc/config"

def replace(file, old, new):
    p = root / file
    text = p.read_text()
    if new in text:
        return
    if text.count(old) != 1:
        sys.exit(f"gcc.py: {file} is not the version this was written for")
    p.write_text(text.replace(old, new))

replace("linux.h", '''	builtin_define_std ("linux");				\\
	builtin_define_std ("unix");				\\
	builtin_assert ("system=linux");			\\
''', '''	builtin_define ("__minimalos__");			\\
	builtin_define_std ("unix");				\\
	builtin_assert ("system=minimalos");			\\
''')

replace("i386/gnu-user64.h", '''  %{!shared: \\
    %{!static: \\
      %{!static-pie: \\
	%{rdynamic:-export-dynamic} \\
	%{" SPEC_32 ":-dynamic-linker " GNU_USER_DYNAMIC_LINKER32 "} \\
	%{" SPEC_64 ":-dynamic-linker " GNU_USER_DYNAMIC_LINKER64 "} \\
	%{" SPEC_X32 ":-dynamic-linker " GNU_USER_DYNAMIC_LINKERX32 "}}} \\
    %{static:-static} %{static-pie:-static -pie --no-dynamic-linker -z text}}"
''', '''  %{!shared:%{!r:-static -pie --no-dynamic-linker -z text -z noexecstack}}"
''')

# -static, -static-pie and -no-pie: every program is one kind already.
replace("i386/gnu-user64.h", '''#undef	LINK_SPEC
''', '''#undef	SUBTARGET_DRIVER_SELF_SPECS
#define SUBTARGET_DRIVER_SELF_SPECS "%<static %<static-pie %<no-pie"

#undef	LINK_SPEC
''')
