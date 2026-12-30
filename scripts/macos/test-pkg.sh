#!/bin/bash
# Copyright © 2026 Owlet Records
#
# This file is part of Feathers.
#
# Feathers is free software: you can redistribute it and/or modify it under the terms of the GNU
# General Public License as published by the Free Software Foundation, either version 3 of the
# License, or (at your option) any later version.
#
# This program is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without
# even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
# General Public License for more details.
#
# You should have received a copy of the GNU General Public License along with this program. If not,
# see <https://www.gnu.org/licenses/>.
#
# Build the installer package and install it for real, into THIS account's plugin folders. Meant for CI:
#
#   scripts/macos/test-pkg.sh <folder holding the four bundles> <version> <output.pkg>
#
# Installed without sudo, from a copy carrying the quarantine flag a browser would set. The command-line
# installer does not ask Gatekeeper, so this proves where the files land and that they carry no quarantine,
# not what the first open looks like.
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
bash "$here/build-pkg.sh" "$1" "$2" "$3"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
cp "$3" "$work/test.pkg"
xattr -w com.apple.quarantine "0081;00000000;Safari;" "$work/test.pkg"
d="$HOME/Library/Audio/Plug-Ins"
# A file from an older version must not survive inside the bundle.
mkdir -p "$d/CLAP/feathers.clap/Contents"
touch "$d/CLAP/feathers.clap/Contents/stale"
installer -pkg "$work/test.pkg" -target CurrentUserHomeDirectory
for b in CLAP/feathers.clap CLAP/feathers-chain.clap VST3/feathers.vst3 VST3/feathers-chain.vst3; do
	diff -r "$1/${b#*/}" "$d/$b"
	test -O "$d/$b" || { echo "$b does not belong to the user"; exit 1; }
	if xattr -lr "$d/$b" | grep -q com.apple.quarantine; then echo "$b is QUARANTINED"; exit 1; fi
	echo "ok  $d/$b"
done
