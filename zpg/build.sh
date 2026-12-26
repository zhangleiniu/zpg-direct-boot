#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Builds RetroArch (single-file "griffin" build), zpgd and vpad into out/.
# Needs git and Android NDK r27c: export ANDROID_NDK=/path/to/android-ndk-r27c
cd "$(dirname "$0")/.." || exit 1
R=retroarch; TAG=v1.22.2; PATCH=zpg/retroarch-$TAG.patch
CC=$(ls "$ANDROID_NDK"/toolchains/llvm/prebuilt/*/bin/clang{,.exe} 2>/dev/null | head -1)
[ -n "$CC" ] || { echo "Set ANDROID_NDK to an Android NDK r27c directory"; exit 1; }
[ -d $R ] || git -c advice.detachedHead=false clone -c core.autocrlf=false --depth 1 -b $TAG https://github.com/libretro/RetroArch.git $R || exit 1
# apply the patch unless it is already applied
git -C $R apply --reverse --check ../$PATCH 2>/dev/null || git -C $R apply ../$PATCH || exit 1
mkdir -p out
T="--target=armv7a-linux-androideabi21 -march=armv7-a -mcpu=krait -mfpu=neon-vfpv4 -mfloat-abi=softfp -marm -O2 -pthread"
D="-DHAVE_ZPG -DHAVE_GRIFFIN -DRARCH_INTERNAL -DHAVE_NEON -D__ARM_NEON__ -DHAVE_STB_VORBIS -DHAVE_LANGEXTRA -DHAVE_DYNAMIC -DHAVE_DYLIB
 -DHAVE_OPENGL -DHAVE_OPENGLES -DHAVE_OPENGLES3 -DHAVE_EGL -DHAVE_GLSL -DHAVE_SHADERPIPELINE -DHAVE_MENU -DHAVE_XMB -DHAVE_OZONE -DHAVE_RGUI
 -DHAVE_CONFIGFILE -DHAVE_PATCH -DHAVE_DSP_FILTER -DHAVE_VIDEO_FILTER -DHAVE_FILTERS_BUILTIN -DHAVE_SCREENSHOTS -DHAVE_REWIND -DHAVE_CHEATS
 -DHAVE_ZLIB -DHAVE_NO_BUILTINZLIB -DHAVE_ZSTD -DZSTD_DISABLE_ASM -DHAVE_7ZIP -D_7ZIP_ST -DHAVE_RPNG -DHAVE_RJPEG -DHAVE_RBMP -DHAVE_RTGA
 -DINLINE=inline -DHAVE_THREADS -D__LIBRETRO__ -DHAVE_NETWORKING -DHAVE_NETWORK_CMD -DHAVE_IFINFO -DWANT_IFADDRS -DHAVE_LIBRETRODB -DHAVE_STB_FONT
 -DHAVE_IMAGEVIEWER -DHAVE_CC_RESAMPLER -DHAVE_FLAC -DHAVE_DR_FLAC -DHAVE_DR_MP3 -DHAVE_CHD -DWANT_SUBCODE -DWANT_RAW_DATA_SECTOR -DHAVE_RUNAHEAD
 -DHAVE_AUDIOMIXER -DHAVE_RWAV -DHAVE_XDELTA -DHAVE_CORE_INFO_CACHE -DHAVE_GFX_WIDGETS -DHAVE_SL -DHAVE_LROUND -DFLAC__HAS_OGG=0 -DHAVE_OVERLAY"
I="-I$R -I$R/libretro-common/include -I$R/deps -I$R/deps/stb -I$R/deps/7zip -I$R/deps/zstd/lib -I$R/deps/libFLAC/include"
"$CC" $T zpg/vpad.c -o out/vpad & v=$!
"$CC" $T -DBINDER_IPC_32BIT zpg/zpgd.c -o out/zpgd -ldl & z=$!
"$CC" $T -std=gnu99 -Wno-everything -Werror=implicit-function-declaration $D -DFLAC_PACKAGE_VERSION='"retroarch"' $I -c $R/griffin/griffin.c -o out/griffin.o & a=$!
"$CC" $T -std=gnu++11 -fno-rtti -Wno-everything $D $I -c $R/griffin/griffin_cpp.cpp -o out/griffin_cpp.o & b=$!
wait $v && wait $z && wait $a && wait $b || exit 1
CXX=${CC%.exe}++; [ "$CC" = "${CC%.exe}" ] || CXX=$CXX.exe
"$CXX" $T -static-libstdc++ out/griffin.o out/griffin_cpp.o -o out/retroarch -lEGL -lGLESv3 -lOpenSLES -landroid -llog -lz -lm -ldl && ls -l out/retroarch out/zpgd out/vpad
