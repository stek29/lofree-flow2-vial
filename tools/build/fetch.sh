#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
# Fetches what the build needs and isn't there yet: Vial (the submodule vial-qmk, at the commit this repository names) and
# those of Vial's own submodules that this keyboard uses. It only downloads. A checkout with local changes or at another
# commit is left alone: then it stops.
set -eu
cd "$(dirname "$0")/../.."
needed="lib/chibios lib/chibios-contrib lib/lufa lib/printf"

die() { echo "error: $*" >&2; exit 1; }
retry() { # command: the network may fail for a moment
  n=1
  until "$@"; do
    [ $n -lt 4 ] || die "can't fetch: $*"
    n=$((n + 1)); sleep 3
  done
}

want=$(git rev-parse :vial-qmk)
[ -e vial-qmk/.git ] || retry git submodule update -q --init --depth 1 vial-qmk
have=$(git -C vial-qmk rev-parse HEAD)
[ "$have" = "$want" ] || die "vial-qmk is at $have, but this repository names $want.
To go to the named commit: git submodule update --depth 1 vial-qmk
To name another one: tools/update-vial.sh COMMIT"

changed=$(git -C vial-qmk status --porcelain --ignore-submodules=all)
[ -z "$changed" ] || die "vial-qmk has local changes, the build wants the plain commit:
$changed"
for path in $needed; do
  [ -e "vial-qmk/$path/.git" ] || continue
  changed=$(git -C "vial-qmk/$path" status --porcelain)
  [ -z "$changed" ] || die "vial-qmk/$path has local changes, the build wants the plain commit:
$changed"
done

for path in $needed; do
  if [ ! -e "vial-qmk/$path/.git" ] || [ "$(git -C "vial-qmk/$path" rev-parse HEAD)" != "$(git -C vial-qmk rev-parse ":$path")" ]; then
    retry git -C vial-qmk submodule update -q --init --depth 1 "$path"
  fi
done
