#!/bin/sh
# Archipelago fork: add what the Archipelago connection needs to a folder
# unpacked from launcher/windows/package.sh's zip: the C++ runtime the engine
# now links (libc++.dll, libunwind.dll from llvm-mingw) and the licences of
# APCpp (LGPL-2.1) and the libraries it brings (IXWebSocket, jsoncpp, zlib,
# mbedTLS), stb_image's (Custom Graffiti) and the Archipelago logo's (the
# Graffiti Soul's model).
#   port/rando/package_ap.sh <unpacked folder> <llvm-mingw dir> <APCpp checkout> <build dir>
set -e
dir="${1:?the unpacked package folder}"; tc="${2:?the llvm-mingw directory}"
ap="${3:?the APCpp checkout}"; build="${4:?the CMake build directory}"
install -m 644 "$tc/x86_64-w64-mingw32/bin/libc++.dll" "$tc/x86_64-w64-mingw32/bin/libunwind.dll" "$dir/engine/"
"$tc/bin/llvm-strip" --strip-debug "$dir/engine/libc++.dll" "$dir/engine/libunwind.dll"
mkdir -p "$dir/licences"
crlf() { sed 's/$/\r/' "$1" > "$2"; }
crlf "$ap/LICENSE"                          "$dir/licences/APCpp-LICENSE.txt"
crlf "$ap/IXWebSocket/LICENSE.txt"          "$dir/licences/IXWebSocket-LICENSE.txt"
crlf "$ap/jsoncpp/LICENSE"                  "$dir/licences/jsoncpp-LICENSE.txt"
crlf "$ap/zlib/LICENSE"                     "$dir/licences/zlib-LICENSE.txt"
crlf "$build/apcpp/mbedtls-3.6.4/LICENSE"   "$dir/licences/mbedtls-LICENSE.txt"
crlf "$tc/LICENSE.TXT"                      "$dir/licences/llvm-mingw-LICENSE.txt"
# stb_image (Custom Graffiti's picture reader): its licence is the end of the header
sed -n '/^This software is available under 2 licenses/,/^\*\//p' "$(dirname "$0")/stb_image.h" | sed '$d' \
    | sed 's/$/\r/' > "$dir/licences/stb_image-LICENSE.txt"
[ -s "$dir/licences/stb_image-LICENSE.txt" ] || { echo "stb_image's licence not found"; exit 1; }
# the Archipelago logo: the Graffiti Soul's model is drawn after it, the Mystery Tape carries it (rando_soul.c)
printf '%s\r\n' "The Archipelago logo is (c) 2022 by Krista Corkos and Christopher Wilson and is licensed under" \
    "Attribution-NonCommercial 4.0 International (CC BY-NC 4.0). To view a copy of this license, visit" \
    "http://creativecommons.org/licenses/by-nc/4.0/" "" \
    "The Graffiti Soul's model in this fork (port/rando/rando_soul.c) is drawn after it: six balls in a ring in the" \
    "logo's colours, made more saturated. The Mystery Tape carries the logo itself (port/rando/rando_aplogo.h," \
    "made by tools/archipelago/aplogo.py from Archipelago's data/icon.png: shrunk a little, with a black border" \
    "added around its circles)." > "$dir/licences/Archipelago-logo-LICENSE.txt"
echo "engine needs:"; "$tc/bin/llvm-objdump" -p "$dir/engine/jsrf_recomp.exe" | sed -n 's/^ *DLL Name: */  /p' | grep -v '^  api-ms-win-crt' | tr '\n' ' '; echo
for d in $("$tc/bin/llvm-objdump" -p "$dir/engine/jsrf_recomp.exe" | sed -n 's/^ *DLL Name: *//p' | grep -iv '^api-ms-win\|^kernel32\|^user32\|^shell32\|^winmm\|^ws2_32\|^wsock32\|^crypt32\|^bcrypt\|^gdi32\|^ole32\|^advapi32\|^comdlg32'); do
    [ -f "$dir/engine/$d" ] || { echo "missing beside the engine: $d"; exit 1; }
done
echo "all DLLs the engine needs are beside it"
