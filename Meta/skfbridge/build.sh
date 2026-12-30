#!/bin/sh
# 构建 SKF 客户端证书桥接库 (libskfbridge.so) 与独立自检程序。
# 用法: build.sh [输出目录]
#   依赖: Ukey 源码(core/SkfApi 等) 与 vcpkg 的 Tongsuo OpenSSL。
set -e
LADYBIRD_ROOT=$(cd "$(dirname "$0")/../.." && pwd)
UKKEY_SRC=${UKKEY_SRC:-/home_hdd/donghui/projects/independenter/alg-tool/Ukey/src}
OUT=${1:-"$LADYBIRD_ROOT/Build/release/lib"}
VCPKG_INC="$LADYBIRD_ROOT/Build/release/vcpkg_installed/x64-linux-dynamic/include"
VCPKG_LIB="$LADYBIRD_ROOT/Build/release/vcpkg_installed/x64-linux-dynamic/lib"

mkdir -p "$OUT"
g++ -O2 -fPIC -shared -std=c++20 \
    -I "$UKKEY_SRC" -I "$VCPKG_INC" \
    "$LADYBIRD_ROOT/Meta/skfbridge/skfbridge.cpp" \
    "$UKKEY_SRC/core/SkfApi.cpp" \
    -L "$VCPKG_LIB" -Wl,-rpath,"$VCPKG_LIB" -lssl -lcrypto -ldl \
    -o "$OUT/libskfbridge.so"
g++ -O2 -fPIC -std=c++20 -DSKF_STANDALONE \
    -I "$UKKEY_SRC" -I "$VCPKG_INC" \
    "$LADYBIRD_ROOT/Meta/skfbridge/skfbridge.cpp" \
    "$UKKEY_SRC/core/SkfApi.cpp" \
    -L "$VCPKG_LIB" -Wl,-rpath,"$VCPKG_LIB" -lssl -lcrypto -ldl \
    -o "$OUT/skfbridge_selftest"
echo "built: $OUT/libskfbridge.so  $OUT/skfbridge_selftest"
