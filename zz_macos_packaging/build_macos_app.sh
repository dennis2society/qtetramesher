#!/bin/bash
# Builds QTetraMesher.app and QTetraMesher-<version>-arm64_macOS.dmg from an existing
# Release build in build/.
# Usage: SOFA_LIBS_PATH=<sofa>/lib GMSH_LIBS_PATH=<gmsh-sdk>/lib \
#          zz_macos_packaging/build_macos_app.sh [version]
# The version (argument, or APP_VERSION env var) defaults to the one in CMakeLists.txt.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
BUILD="$ROOT/build"
SOFA_LIBS_PATH="${SOFA_LIBS_PATH:-/opt/sofa_git/build/install/lib}"
GMSH_LIBS_PATH="${GMSH_LIBS_PATH:-/opt/gmsh_git/build/install/lib}"
BREW_PREFIX="${BREW_PREFIX:-$(brew --prefix 2>/dev/null || echo /opt/homebrew)}"
MACDEPLOYQT="${MACDEPLOYQT:-$(command -v macdeployqt || echo "${QT_ROOT_DIR:-}/bin/macdeployqt")}"
MIN_MACOS="${MIN_MACOS:-26.0}"

DEFAULT_VERSION="$(sed -nE 's/^project\(QTetraMesher VERSION ([0-9.]+)\).*/\1/p' "$ROOT/CMakeLists.txt" | head -n1)"
DEFAULT_VERSION+="$(sed -nE 's/^set\(QTM_VERSION_SUFFIX[[:space:]]+"([^"]*)"\).*/\1/p' "$ROOT/CMakeLists.txt" | head -n1)"
VERSION="${1:-${APP_VERSION:-$DEFAULT_VERSION}}"
NAME="QTetraMesher-$VERSION-arm64_macOS"

[ -x "$BUILD/QTetraMesher" ] || { echo "build/QTetraMesher not found" >&2; exit 1; }
[ -x "$MACDEPLOYQT" ] || { echo "macdeployqt not found, set MACDEPLOYQT" >&2; exit 1; }

APP="$BUILD/QTetraMesher.app"
rm -rf "$APP"
mkdir -p "$APP/Contents/MacOS" "$APP/Contents/Frameworks" "$APP/Contents/Resources"
cp "$BUILD/QTetraMesher" "$APP/Contents/MacOS/"
# the project's libraries, geogram and TBB are copied to build/ by the POST_BUILD steps
find "$BUILD" -maxdepth 1 -name '*.dylib' -exec cp -L {} "$APP/Contents/Frameworks/" \;
cp -R "$ROOT/data" "$APP/Contents/Resources/"

ICONSET="$BUILD/qtetramesher.iconset"
rm -rf "$ICONSET"
mkdir -p "$ICONSET"
cp "$ROOT/resources/qtetramesher_16.png" "$ICONSET/icon_16x16.png"
cp "$ROOT/resources/qtetramesher_32.png" "$ICONSET/icon_16x16@2x.png"
cp "$ROOT/resources/qtetramesher_32.png" "$ICONSET/icon_32x32.png"
cp "$ROOT/resources/qtetramesher_64.png" "$ICONSET/icon_32x32@2x.png"
cp "$ROOT/resources/qtetramesher_128.png" "$ICONSET/icon_128x128.png"
cp "$ROOT/resources/qtetramesher_256.png" "$ICONSET/icon_128x128@2x.png"
cp "$ROOT/resources/qtetramesher_256.png" "$ICONSET/icon_256x256.png"
iconutil -c icns "$ICONSET" -o "$APP/Contents/Resources/qtetramesher.icns"

cat > "$APP/Contents/Info.plist" <<EOF
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
  <key>CFBundleName</key><string>QTetraMesher</string>
  <key>CFBundleDisplayName</key><string>QTetraMesher</string>
  <key>CFBundleExecutable</key><string>QTetraMesher</string>
  <key>CFBundleIdentifier</key><string>de.dennis2society.qtetramesher</string>
  <key>CFBundleIconFile</key><string>qtetramesher.icns</string>
  <key>CFBundlePackageType</key><string>APPL</string>
  <key>CFBundleShortVersionString</key><string>$VERSION</string>
  <key>CFBundleVersion</key><string>$VERSION</string>
  <key>LSMinimumSystemVersion</key><string>$MIN_MACOS</string>
  <key>NSHighResolutionCapable</key><true/>
</dict>
</plist>
EOF

# Copies Qt, SOFA, GMSH and Homebrew libraries into the bundle and rewrites the
# install names to @executable_path/../Frameworks.
DEPLOY_ARGS=(-verbose=1 -always-overwrite
  "-libpath=$BUILD" "-libpath=$SOFA_LIBS_PATH" "-libpath=$GMSH_LIBS_PATH"
  "-libpath=$BREW_PREFIX/lib")
for lib in "$APP"/Contents/Frameworks/*.dylib; do
  DEPLOY_ARGS+=("-executable=$lib")
done
"$MACDEPLOYQT" "$APP" "${DEPLOY_ARGS[@]}"

is_macho() { file -b "$1" | grep -q 'Mach-O'; }

# Removes the absolute rpaths into the build machine (build tree, SDKs, Homebrew)
while IFS= read -r -d '' f; do
  is_macho "$f" || continue
  otool -l "$f" | awk '/cmd LC_RPATH/{getline; getline; print $2}' | while read -r rp; do
    case "$rp" in
      /*) install_name_tool -delete_rpath "$rp" "$f" ;;
    esac
  done
done < <(find "$APP/Contents" -type f -print0)
if ! otool -l "$APP/Contents/MacOS/QTetraMesher" | grep -q '@executable_path/../Frameworks'; then
  install_name_tool -add_rpath @executable_path/../Frameworks "$APP/Contents/MacOS/QTetraMesher"
fi

# Every dependency must be a system library or inside the bundle
BAD=0
while IFS= read -r -d '' f; do
  is_macho "$f" || continue
  # otool -L also lists a library's own install name, which is not a dependency
  id="$(otool -D -arch arm64 "$f" | tail -n +2)"
  while read -r dep; do
    [ "$dep" != "$id" ] || continue
    case "$dep" in
      /usr/lib/*|/System/*) ;;
      @executable_path/../Frameworks/*)
        [ -e "$APP/Contents/Frameworks/${dep#@executable_path/../Frameworks/}" ] ||
          { echo "Missing: $f -> $dep" >&2; BAD=1; } ;;
      @rpath/*)
        [ -e "$APP/Contents/Frameworks/${dep#@rpath/}" ] ||
          { echo "Missing: $f -> $dep" >&2; BAD=1; } ;;
      @loader_path/*) ;;
      *) echo "Not bundled: $f -> $dep" >&2; BAD=1 ;;
    esac
  done < <(otool -L -arch arm64 "$f" | tail -n +2 | awk '{print $1}')
done < <(find "$APP/Contents" -type f -print0)
[ "$BAD" -eq 0 ] || { echo "The bundle references libraries outside of it." >&2; exit 1; }

# Apple Silicon only runs signed code: ad-hoc signature (not notarized)
codesign --force --deep --sign - "$APP"
codesign --verify --deep --strict "$APP"

DMG_DIR="$BUILD/dmg"
rm -rf "$DMG_DIR"
mkdir -p "$DMG_DIR"
cp -R "$APP" "$DMG_DIR/"
ln -s /Applications "$DMG_DIR/Applications"
OUT="$ROOT/$NAME.dmg"
rm -f "$OUT"
# hdiutil fails now and then with "Resource busy" on CI machines
for attempt in 1 2 3; do
  if hdiutil create -volname QTetraMesher -srcfolder "$DMG_DIR" -ov -format UDZO "$OUT"; then
    break
  fi
  [ "$attempt" -lt 3 ] || exit 1
  sleep 5
done

echo "Done: $OUT"
