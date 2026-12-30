#!/bin/sh
# Adds the built-in Archipelago client to a JSRF Unleashed 0.6.11 source tree
# (github.com/JuMatt/JetSetRadioFuture-Unleashed, tag v0.6.11): applies
# hooks.patch (small hooks in its own files, its Android app's build, and the
# credits in NOTICE), copies port/rando/ into it, and puts in the blue icon
# (launcher/). Then build as README.md here says.
#
#   jsrf-unleashed/apply.sh /path/to/JetSetRadioFuture-Unleashed
set -e
here=$(cd "$(dirname "$0")" && pwd)
tree=${1:?usage: apply.sh <JSRF Unleashed source tree>}
if [ ! -f "$tree/port/recomp_manual.c" ] || [ ! -f "$tree/src/nv2a_gl/nv2a_gl.c" ]; then
    echo "not a JSRF Unleashed source tree: $tree" >&2; exit 1
fi
if [ -d "$tree/port/rando" ]; then
    echo "$tree already has port/rando: start from a clean v0.6.11 tree" >&2; exit 1
fi
cd "$tree"
if git rev-parse --git-dir > /dev/null 2>&1; then
    git apply --check "$here/hooks.patch" 2> /dev/null || {
        echo "hooks.patch does not fit this tree: it was made for JSRF Unleashed 0.6.11 (git checkout v0.6.11)" >&2; exit 1; }
    git apply "$here/hooks.patch"
else
    patch -p1 --dry-run < "$here/hooks.patch" > /dev/null || {
        echo "hooks.patch does not fit this tree: it was made for JSRF Unleashed 0.6.11" >&2; exit 1; }
    patch -p1 < "$here/hooks.patch" > /dev/null
fi
mkdir -p port/rando
cp -R "$here"/port/rando/. port/rando/
chmod +x port/rando/package_ap.sh
cp "$here"/launcher/icon/AppIcon.iconset/*.png launcher/icon/AppIcon.iconset/
cp "$here"/launcher/windows/jsrf.ico launcher/windows/
echo "The Archipelago client is in $tree (port/rando, hooks in its own files and NOTICE, the blue icon)."
echo "APCpp's patch for the next step: $tree/port/rando/apcpp-fork.patch"
