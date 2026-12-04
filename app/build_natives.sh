#!/bin/bash
# Builds the native parts of the X DiVE Mod Loader and puts them where Gradle packages them.
#   libxdtool.so  root worker (converter + installer + launcher), one per ABI (it is an executable)
#   libxdmod.so   the ARM64 mod library loaded into the game (ARM64 on every device; emulators translate it)
#   libxdboot.so  x86_64 emulators only: loads libxdmod.so through Java so the emulator's ARM translation runs it
set -e
V=${1:-0.0.9alpha}
H="$(cd "$(dirname "$0")" && pwd)"; R="$H/.."; N="$LOCALAPPDATA/Android/Sdk/ndk/27.0.12077973/toolchains/llvm/prebuilt/windows-x86_64/bin"; O="$R/build/natives"
mkdir -p "$O/arm64" "$O/x86_64" "$H/android/app/src/main/jniLibs/arm64-v8a" "$H/android/app/src/main/jniLibs/x86_64"
for a in aarch64 x86_64; do d=$([ $a = aarch64 ] && echo arm64 || echo x86_64)
  "$N/clang.exe" --target=$a-linux-android28 -O2 -fPIE -c "$H/third_party/lz4/lz4.c" -o "$O/$d/lz4.o"
  "$N/clang.exe" --target=$a-linux-android28 -O2 -fPIE -c "$H/third_party/lzma/LzmaDec.c" -o "$O/$d/lzmadec.o"
  "$N/clang++.exe" --target=$a-linux-android28 -std=c++17 -O2 -fPIE -pie -static-libstdc++ -w -ffile-prefix-map="$R"=. -ffile-prefix-map="$H"=app -DXD_VERSION="\"$V\"" -DXD_TOOL_VERSION="\"$V\"" \
    "$H"/xdtool/{main,convert,unity,textures,device,saves}.cpp "$O/$d/lz4.o" "$O/$d/lzmadec.o" -o "$O/$d/libxdtool.so"
done
"$N/clang++.exe" --target=aarch64-linux-android24 -std=c++17 -shared -fPIC -O2 -static-libstdc++ -fvisibility=hidden -ffile-prefix-map="$R"=. -Wl,-z,max-page-size=16384 -DXD_VERSION="\"$V\"" "$R/core/xdmod.cpp" -o "$O/arm64/libxdmod.so" -llog -ldl
"$N/clang.exe" --target=x86_64-linux-android24 -D_GNU_SOURCE -shared -fPIC -O2 "$R/inject/boot_x64.c" -o "$O/x86_64/libxdboot.so" -llog -ldl
J="$H/android/app/src/main/jniLibs"
cp "$O/arm64/libxdtool.so" "$O/arm64/libxdmod.so" "$J/arm64-v8a/"
cp "$O/x86_64/libxdtool.so" "$O/x86_64/libxdboot.so" "$J/x86_64/"; cp "$O/arm64/libxdmod.so" "$J/x86_64/libxdmod.so"
ls -la "$J"/*/
