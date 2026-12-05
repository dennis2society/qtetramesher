# macOS app packaging (Apple Silicon)

Builds `build/QTetraMesher.app` and `QTetraMesher-<version>-arm64_macOS.dmg` in the
project root. Used by the [macOS workflow](../.github/workflows/macos-arm64.yml).

## Requirements

- A finished Release build in `build/` (`build/QTetraMesher` must exist)
- `macdeployqt` on the `PATH`, or set `MACDEPLOYQT` (or `QT_ROOT_DIR`)
- The SOFA and GMSH SDKs used for the build, and Homebrew (for `libomp`, assimp, GMP)

## Run

```bash
SOFA_LIBS_PATH=<sofa>/lib GMSH_LIBS_PATH=<gmsh-sdk>/lib \
  zz_macos_packaging/build_macos_app.sh [version]
```

- `version` (argument, or `APP_VERSION`): defaults to the project version plus
  `QTM_VERSION_SUFFIX` in `CMakeLists.txt`
- `MIN_MACOS`: `LSMinimumSystemVersion` of the app (default `26.0`)
- `BREW_PREFIX`: Homebrew prefix (default `brew --prefix`)

## Content

The app contains the executable, the project's libraries, Qt, SOFA, GMSH and the Homebrew
libraries it needs (in `Contents/Frameworks`), and the `data/` example meshes
(`Contents/Resources/data`, used as the start folder of the file dialogs). The script
fails if a library outside the bundle is still referenced.

The app is signed ad-hoc and not notarized. Remove the quarantine flag after download:

```bash
xattr -dr com.apple.quarantine /Applications/QTetraMesher.app
```
