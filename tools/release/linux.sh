#!/bin/bash
# linux.sh <build folder> <folder with older system libraries> <output>
# Links the program again so that it also runs on systems older than the one it was built on. The libraries are those of Steam's
# Linux runtime 4 (steamapps/common/SteamLinuxRuntime_4/steamrt4_platform_*/files/lib/x86_64-linux-gnu).
set -e
here=$(dirname "$(readlink -f "$0")"); build=$(readlink -f "$1"); old=$(readlink -f "$2"); out=$(readlink -m "$3")
mkdir -p "$(dirname "$out")"
sys=$(mktemp -d); trap 'rm -rf "$sys"' EXIT
cp -L "$old"/{libc.so.6,libm.so.6,libmvec.so.1,ld-linux-x86-64.so.2,libssl.so.3,libcrypto.so.3} "$sys"
echo "GROUP($sys/libc.so.6 $(clang++ -print-file-name=libc_nonshared.a) AS_NEEDED($sys/ld-linux-x86-64.so.2))" > "$sys/libc.so"
echo "GROUP($sys/libm.so.6 AS_NEEDED($sys/libmvec.so.1))" > "$sys/libm.so"
# some distributions mark this file as needing a new processor
objcopy --remove-section .note.gnu.property "$(clang++ -print-file-name=Scrt1.o)" "$sys/Scrt1.o"
clang++ -std=c++20 -O2 -c "$here/atomic_wait.cpp" -o "$sys/atomic_wait.o"
cd "$build"
line=$(ninja -t commands UTRecompiled | tail -1 | sed -E "s#-o UTRecompiled#$sys/atomic_wait.o -o $out -B$sys -L$sys -Wl,--allow-shlib-undefined#; s#[^ ]*libssl\.so[^ ]*#$sys/libssl.so.3#g; s#[^ ]*libcrypto\.so[^ ]*#$sys/libcrypto.so.3#g")
bash -c "$line"
strip "$out"
objdump -T "$out" | grep -oE "(GLIBC|GLIBCXX)_[0-9.]+" | sort -Vu | awk -F_ '{ last[$1] = $2 } END { for (k in last) print "needs " k " " last[k] }'
