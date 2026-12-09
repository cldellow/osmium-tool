#!/bin/sh
#
# Build a static osmium binary for Linux, against the libosmium fork
# (https://github.com/cldellow/libosmium) checked out next to this one, in
# ../libosmium. The result, ./osmium, runs without anything else installed.
#
# Needs, on Ubuntu or Debian:
#   apt install build-essential cmake ninja-build libboost-program-options-dev \
#     libprotozero-dev nlohmann-json3-dev zlib1g-dev libbz2-dev libexpat1-dev \
#     liblz4-dev libdeflate-dev
#
set -eu

cd "$(dirname "$0")"
LIB=/usr/lib/$(gcc -print-multiarch)

cmake -S . -B build-static -G Ninja \
    -DCMAKE_BUILD_TYPE=Release \
    -DBUILD_TESTING=OFF \
    -DOSMIUM_INCLUDE_DIR="$PWD/../libosmium/include" \
    -DBoost_USE_STATIC_LIBS=ON \
    -DCMAKE_EXE_LINKER_FLAGS=-static \
    -DZLIB_LIBRARY="$LIB/libz.a" \
    -DBZIP2_LIBRARY_RELEASE="$LIB/libbz2.a" \
    -DEXPAT_LIBRARY="$LIB/libexpat.a" \
    -DLZ4_LIBRARY="$LIB/liblz4.a" \
    -DLIBDEFLATE_LIBRARY="$LIB/libdeflate.a"
cmake --build build-static --target osmium
strip -o osmium build-static/src/osmium
echo "built ./osmium"
