#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Packs a build of Lectern as an AppImage: one file that runs on other distributions.
#
#   packaging/appimage/build.sh build out
#
# leaves out/Lectern-<version>-x86_64.AppImage and the folder it was packed from, out/AppDir.
# Set LECTERN_APPDIR_ONLY=1 to stop once the folder is made.
#
# The AppImage carries every library Lectern uses, the C library and its loader included, so
# it does not depend on how old the host's are. It leaves out the graphics drivers, which
# belong to the host's hardware: Mesa or the vendor's driver, and the libraries beneath them,
# come from the machine it runs on.
#
# Lectern is started through the bundled loader. Qt asks the kernel where the program is, and
# the kernel names the loader, so the loader is installed as usr/bin/lectern and the program
# as usr/bin/lectern.bin. Qt then finds usr/bin/qt.conf and Lectern finds its plugins.
#
# Needs: cmake, Qt 6 with its QML import scanner, squashfs-tools and curl.
set -euo pipefail

[[ $# -eq 2 ]] || { echo "usage: $0 <build dir> <output dir>" >&2; exit 2; }
root=$(cd "$(dirname "$0")/../.." && pwd)
build=$(realpath "$1")
mkdir -p "$2"
out=$(realpath "$2")
appdir=$out/AppDir
version=$(sed -n 's/^project(Lectern VERSION \([0-9.]*\).*/\1/p' "$root/CMakeLists.txt")
qt=/usr/lib/qt6

# The piece that mounts an AppImage and starts it. A dated release, checked before use.
runtime_url=https://github.com/AppImage/type2-runtime/releases/download/20251108/runtime-x86_64
runtime_sha256=2fca8b443c92510f1483a883f60061ad09b46b978b2631c807cd873a47ec260d

# Libraries the host provides: the graphics drivers and what they are built on. The small
# libraries that hand OpenGL calls to a driver (libOpenGL, libGLX, libEGL, libGLdispatch) are
# bundled, because a desktop does not always have libOpenGL installed.
host_only='^(libgbm|libdrm|libvulkan|libglapi|libgallium|libLLVM|libnvidia|libEGL_|libGLX_)'

rm -rf "$appdir"
DESTDIR=$appdir cmake --install "$build" --prefix /usr --strip > /dev/null
lib=$appdir/usr/lib
mkdir -p "$lib"

# ---- Qt's plugins: only those Lectern can use.
plugins=(
	platforms/libqwayland.so platforms/libqxcb.so platforms/libqoffscreen.so
	wayland-shell-integration/libxdg-shell.so
	wayland-graphics-integration-client/libqt-plugin-wayland-egl.so
	wayland-decoration-client/libbradient.so wayland-decoration-client/libadwaita.so
	xcbglintegrations/libqxcb-egl-integration.so xcbglintegrations/libqxcb-glx-integration.so
	imageformats/libqgif.so imageformats/libqico.so imageformats/libqjpeg.so imageformats/libqsvg.so
	iconengines/libqsvgicon.so sqldrivers/libqsqlite.so
	platforminputcontexts/libcomposeplatforminputcontextplugin.so
	platforminputcontexts/libibusplatforminputcontextplugin.so
	platformthemes/libqxdgdesktopportal.so
	texttospeech/libqtexttospeech_speechd.so texttospeech/libqtexttospeech_mock.so
)
for plugin in "${plugins[@]}"; do
	[[ -f $qt/plugins/$plugin ]] || { echo "  no $plugin on this machine, left out"; continue; }
	install -Dm755 "$qt/plugins/$plugin" "$lib/qt6/plugins/$plugin"
done

# ---- The QML modules Lectern imports. A module's folder is copied without the modules that
# happen to be nested in it, which are listed on their own if they are used.
unused_styles='/QtQuick/Controls/(FluentWinUI3|Imagine|Material|Universal)$|/QtQuick/tooling$'
"$qt/qmlimportscanner" -rootPath "$root/src/app" -importPath "$qt/qml" 2> /dev/null \
	| sed -n 's/^ *"path": "\(.*\)",\{0,1\}$/\1/p' | sort -u | while read -r module; do
	[[ -d $module && $module == "$qt"/qml/* ]] || continue
	[[ $module =~ $unused_styles ]] && continue
	target=$lib/qt6/qml/${module#"$qt"/qml/}
	mkdir -p "$target"
	for entry in "$module"/*; do
		if [[ -d $entry ]]; then
			[[ -f $entry/qmldir || ${entry##*/} == designer ]] || cp -r "$entry" "$target/"
		else
			cp "$entry" "$target/"
		fi
	done
done

# ---- What reads signatures loads these by name, from beside libnss3.
for module in libsoftokn3.so libfreeblpriv3.so libfreebl3.so libnssckbi.so libnssdbm3.so; do
	[[ -f /usr/lib/$module ]] && install -m755 "/usr/lib/$module" "$lib/"
done

# ---- Every library those need, and the libraries those need.
mapfile -t elves < <(find "$appdir/usr" -type f \( -name '*.so*' -o -perm -u+x \) -exec sh -c 'head -c4 "$1" | grep -q ELF' _ {} \; -print)
for elf in "${elves[@]}"; do ldd "$elf" 2> /dev/null || true; done \
	| sed -n 's/^[[:space:]]*\([^ ]*\) => \(\/[^ ]*\) (.*$/\1 \2/p' | sort -u | while read -r name path; do
	name=${name##*/}
	[[ $name =~ $host_only || $name == ld-linux-* ]] && continue
	[[ -e $lib/$name ]] || install -m755 "$(realpath "$path")" "$lib/$name"
done

# ---- The loader takes the program's place, and the program stands beside it.
mv "$appdir/usr/bin/lectern" "$appdir/usr/bin/lectern.bin"
install -m755 "$(realpath /usr/lib/ld-linux-x86-64.so.2)" "$appdir/usr/bin/lectern"
cat > "$appdir/usr/bin/qt.conf" <<'CONF'
[Paths]
Prefix = ..
Plugins = lib/qt6/plugins
QmlImports = lib/qt6/qml
CONF

# ---- Text recognition: English, and the model that finds how a page is turned.
for model in eng osd; do
	[[ -f /usr/share/tessdata/$model.traineddata ]] && install -Dm644 "/usr/share/tessdata/$model.traineddata" "$appdir/usr/share/tessdata/$model.traineddata"
done

# ---- The licences of what is bundled, by the package each library came from.
install -Dm644 "$root/THIRD-PARTY.md" "$appdir/usr/share/licenses/lectern/THIRD-PARTY.md"
if command -v pacman > /dev/null; then
	# pacman answers for the files it knows and complains about the rest, which is expected.
	find "$lib" -type f -name '*.so*' -printf '/usr/lib/%P\n' \
		| { xargs -r pacman -Qoq 2> /dev/null || true; } | sort -u | while read -r package; do
		[[ -d /usr/share/licenses/$package ]] && cp -rL "/usr/share/licenses/$package" "$appdir/usr/share/licenses/" 2> /dev/null || true
	done
fi

# ---- What an AppImage is started by, and what a desktop shows for it.
cat > "$appdir/AppRun" <<'RUN'
#!/bin/sh
# Starts Lectern with the libraries packed beside it. The library path is given to the loader
# and not put in the environment, so a browser Lectern opens does not inherit it.
here=$(dirname "$(readlink -f "$0")")
export TESSDATA_PREFIX="$here/usr/share/tessdata"
exec "$here/usr/bin/lectern" --library-path "$here/usr/lib" --argv0 lectern "$here/usr/bin/lectern.bin" "$@"
RUN
chmod +x "$appdir/AppRun"
cp "$appdir/usr/share/applications/lectern.desktop" "$appdir/lectern.desktop"
cp "$appdir/usr/share/icons/hicolor/scalable/apps/lectern.svg" "$appdir/lectern.svg"
ln -sf lectern.svg "$appdir/.DirIcon"

echo "AppDir: $(find "$lib" -maxdepth 1 -type f | wc -l) libraries, $(du -sh "$appdir" | cut -f1)"
[[ ${LECTERN_APPDIR_ONLY:-0} == 1 ]] && exit 0

# ---- One file: the runtime, then the folder as a compressed image.
curl -fsSL -o "$out/runtime" "$runtime_url"
echo "$runtime_sha256  $out/runtime" | sha256sum -c - > /dev/null
image=$out/Lectern-$version-x86_64.AppImage
mksquashfs "$appdir" "$out/image.squashfs" -root-owned -noappend -comp zstd -Xcompression-level 19 -b 1M -quiet -no-progress
cat "$out/runtime" "$out/image.squashfs" > "$image"
chmod +x "$image"
rm "$out/runtime" "$out/image.squashfs"
echo "$image: $(du -h "$image" | cut -f1)"
