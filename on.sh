#!/usr/bin/env bash
# Sends this tree to a machine and runs one command there: ./on.sh HOST 'bazel test //...'
#
# Rattle needs x86-64 Linux. The tree goes into a fresh folder that then takes the place of the
# old one, so a deleted proof or spec can't linger. Bazel's output and build/ stay.
set -euo pipefail
cd "$(dirname "$0")"
host=$1
on() { ssh -o BatchMode=yes -o RemoteCommand=none -o RequestTTY=no "$host" "$@"; }
git ls-files -co --exclude-standard -z | while IFS= read -r -d '' f; do if [ -e "$f" ]; then printf '%s\0' "$f"; fi; done |
	COPYFILE_DISABLE=1 tar --no-xattrs --null -T - -cf - | on '
set -e
mkdir -p ~/rattle-work && cd ~/rattle-work
rm -rf geo.new && mkdir geo.new && tar -xf - -C geo.new
fast=/opt/dlami/nvme; [ -d "$fast" ] || fast=$HOME/rattle-work
mkdir -p "$fast/rattle-geo-build" && ln -s "$fast/rattle-geo-build" geo.new/build
[ ! -e user.bazelrc ] || cp user.bazelrc geo.new/
rm -rf geo.old; [ ! -e geo ] || mv geo geo.old
mv geo.new geo && rm -rf geo.old'
on "export PATH=\$HOME/rattle-work/bin:\$HOME/.cargo/bin:\$PATH; cd ~/rattle-work/geo && $2"
