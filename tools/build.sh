#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
# Builds the firmware into build/, and checks that saved settings stay readable (tools/settings/).
# Usage: tools/build.sh [--save-settings]    (the option: after a new settings version, save the new places)
# Needs git, Docker and Python 3. The first run downloads Vial and makes the Docker image, later ones need no network.
set -eu
cd "$(dirname "$0")/.."
root=$(pwd)
case $# in 0) ;; 1) [ "$1" = --save-settings ] || { sed -n 2,4p "$0" >&2; exit 2; } ;; *) sed -n 2,4p "$0" >&2; exit 2 ;; esac

version=$(python3 tools/settings/check.py version)
tools/build/fetch.sh

# The image is named after the content of its Dockerfile, so a changed file makes a new one.
image=flow2-build:$(git hash-object tools/build/Dockerfile | cut -c1-12)
docker image inspect "$image" >/dev/null 2>&1 || docker build -t "$image" - < tools/build/Dockerfile

rm -rf build/work build/out build/checks-failed build/flow2_68_vial.* build/SHA256SUMS build/build.txt
mkdir -p build/work build/out
status=0
docker run --rm --network none --cap-drop ALL --security-opt no-new-privileges -u "$(id -u):$(id -g)" -e HOME=/tmp -e VERSION="$version" \
  -v "$root/vial-qmk:/q:ro" -v "$root/keyboards:/boards:ro" -v "$root/tools/settings:/settings:ro" \
  -v "$root/build/work:/w" -v "$root/build/out:/out" "$image" sh -c '
set -eu
# Vial and our keyboard meet in a copy. vial-qmk itself is read only.
cd /q
for e in $(ls -A | grep -v -x -e .git -e keyboards -e lib); do cp -a "$e" /w/; done
mkdir /w/keyboards /w/lib
for d in /q/lib/*; do ln -s "$d" /w/lib/; done
cp -a /boards/. /w/keyboards/
# Vial takes a random build id each time, and a new id erases the saved settings. Ours is the settings version.
printf "def main():\n    print(\"#define BUILD_ID ((uint32_t)0x$VERSION)\")\n\nif __name__ == \"__main__\":\n    main()\n" > /w/util/build_id.py
cd /w
make -j"$(nproc)" SKIP_GIT=yes COLOR=false BUILD_DIR=/out lofree/flow2:vial >/out/build.log 2>&1 || { tail -n 60 /out/build.log; exit 1; }
arm-none-eabi-gcc @/out/obj_lofree_flow2_vial/cflags.txt -I/w -I/w/keyboards/lofree/flow2 -S -o /out/places.s /settings/places.c
sed -n "s/^@= \(.*\) \([0-9-]*\)$/\1 = \2/p" /out/places.s > /out/places.txt
' || status=$?
[ $status = 0 ] || { echo "error: the build failed; everything it said is in build/out/build.log" >&2; exit 1; }

# An image that fails the settings check goes into a folder of its own, so that it isn't flashed by mistake.
check=0
python3 tools/settings/check.py ${1:+--save} || check=1
to=build; [ $check = 0 ] || to=build/checks-failed
mkdir -p "$to"
for e in bin elf; do cp "build/out/lofree_flow2_vial.$e" "$to/flow2_68_vial.$e"; done
{
  echo "commit: $(git rev-parse HEAD 2>/dev/null || echo none)$([ -z "$(git status --porcelain 2>/dev/null)" ] || echo ' with local changes')"
  echo "Vial commit: $(git -C vial-qmk rev-parse HEAD)"
  echo "settings version: $version"
} > "$to/build.txt"
python3 - "$to" flow2_68_vial.bin flow2_68_vial.elf <<'EOF'
import hashlib, pathlib, sys
to, *names = sys.argv[1:]
sums = {name: hashlib.sha256((pathlib.Path(to) / name).read_bytes()).hexdigest() for name in names}
(pathlib.Path(to) / "SHA256SUMS").write_text("".join(f"{sha}  {name}\n" for name, sha in sums.items()))
print(f"{to}/{names[0]}: {(pathlib.Path(to) / names[0]).stat().st_size} of 131072 bytes, sha256 {sums[names[0]]}")
EOF
exit $check
