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
# Build the macOS installer package (the one that opens in Apple's Installer app):
#
#   scripts/macos/build-pkg.sh <folder holding the four bundles> <version, e.g. 0.5.1> <output.pkg>
#
# It installs into ~/Library/Audio/Plug-Ins, the same folders install.sh uses: the update notice in the
# editor offers install.sh, and a second set of folders would leave two versions side by side. A home
# folder install also needs no administrator password from Installer itself.
#
# The package is NOT signed: that takes an Apple Developer ID. macOS blocks the first open of a
# downloaded copy, and the user allows it once in System Settings > Privacy & Security.
set -euo pipefail

[ $# -eq 3 ] || { echo "usage: build-pkg.sh <bundle folder> <version> <output.pkg>" >&2; exit 2; }
src="$(cd "$1" && pwd)"
version="$2"
out="$3"
here="$(cd "$(dirname "$0")" && pwd)"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
mkdir "$work/packages"

# component <clap|vst3> <plug-in folder name>: one package per format, so each is a checkbox under Customize.
component() {
	local ext="$1" folder="$2" root="$work/root-$1" scripts="$work/scripts-$1" b i
	mkdir -p "$root/Library/Audio/Plug-Ins/$folder" "$scripts"
	for b in "feathers.$ext" "feathers-chain.$ext"; do
		[ -d "$src/$b" ] || { echo "build-pkg.sh: $src/$b is missing" >&2; exit 1; }
		ditto --noextattr --noqtn "$src/$b" "$root/Library/Audio/Plug-Ins/$folder/$b"
	done

	# NOT RELOCATABLE. By default Installer looks for a bundle with the same identifier anywhere on the disk
	# and updates THAT one: on a machine with a build tree, the plugin would land in the build tree.
	# Not version-checked either, so that going back to an older release works.
	pkgbuild --analyze --root "$root" "$work/$ext.plist" >/dev/null
	i=0
	while /usr/libexec/PlistBuddy -c "Print :$i" "$work/$ext.plist" >/dev/null 2>&1; do
		plutil -replace "$i.BundleIsRelocatable" -bool NO "$work/$ext.plist"
		plutil -replace "$i.BundleIsVersionChecked" -bool NO "$work/$ext.plist"
		i=$((i + 1))
	done

	# $2 is the folder the package installs into. Remove the old copies first, so no stale file stays inside a bundle.
	cat > "$scripts/preinstall" <<EOF
#!/bin/bash
set -eu
dir="\${2%/}/Library/Audio/Plug-Ins/$folder"
rm -rf "\$dir/feathers.$ext" "\$dir/feathers-chain.$ext"
EOF
	# A quarantined plugin that is not notarised is refused by the DAW, usually without a word.
	cat > "$scripts/postinstall" <<EOF
#!/bin/bash
dir="\${2%/}/Library/Audio/Plug-Ins/$folder"
xattr -dr com.apple.quarantine "\$dir/feathers.$ext" "\$dir/feathers-chain.$ext" 2>/dev/null
exit 0
EOF
	chmod +x "$scripts/preinstall" "$scripts/postinstall"
	pkgbuild --root "$root" --component-plist "$work/$ext.plist" --scripts "$scripts" --install-location / \
		--identifier "com.owletrecords.feathers.installer.$ext" --version "$version" "$work/packages/$ext.pkg"
}
component clap CLAP
component vst3 VST3

sed "s/@VERSION@/$version/g" "$here/pkg/distribution.xml" > "$work/distribution.xml"
mkdir -p "$(dirname "$out")"
productbuild --distribution "$work/distribution.xml" --package-path "$work/packages" \
	--resources "$here/pkg/resources" "$out"
