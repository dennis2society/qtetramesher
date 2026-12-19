# GitHub Actions workflows

| Workflow | File | Runner | Output |
| --- | --- | --- | --- |
| CI (all platforms) | [ci.yml](ci.yml) | - | Runs the three workflows below in one run |
| Windows build | [windows.yml](windows.yml) | `windows-2022` | Portable zip and Inno Setup installer |
| Linux AppImage | [linux-appimage.yml](linux-appimage.yml) | `ubuntu-22.04` | `QTetraMesher-<version>-x86_64_Linux.AppImage` |
| macOS build (Apple Silicon M5/M6) | [macos-arm64.yml](macos-arm64.yml) | `macos-26` | `QTetraMesher-<version>-arm64_macOS.dmg` |

All workflows build QTetraMesher from source with fTetWild enabled, package it with the
scripts in `zz_installer_windows/`, `zz_linux_packaging/` and `zz_macos_packaging/`, and
upload the result as a build artifact. Nothing is attached to a release automatically.

## Triggers

- **Push to any branch, including `main`:** `ci.yml` builds all three platforms in one run.
  The platforms build independently; the run is only green if all of them succeed, a
  failed platform is shown in red. A new push to the same branch cancels a run of
  that branch that is still in progress.
- **Manual runs:** Actions tab, **CI**, **Run workflow** builds all platforms;
  selecting a single platform workflow builds only that one. The buttons only appear for
  workflow files that exist on `main`; the branch to build is chosen in
  **Use workflow from**.
- Tags do not start any build.

The platform workflows have no triggers of their own besides the manual one; `ci.yml`
calls them (`workflow_call`), so their jobs run inside the CI run.

## Dependencies

Nothing is installed on the runner by hand; all locations are passed to CMake by the
workflow, so no manual path setup is needed.

| Dependency | Windows | Linux | macOS |
| --- | --- | --- | --- |
| Qt 6 | `install-qt-action` (6.9) | `install-qt-action` (6.10) | `install-qt-action` (6.10) |
| CGAL, assimp, Eigen, GMP, Boost | vcpkg (`x64-windows`) | apt (Ubuntu 22.04) | Homebrew (`eigen@3`, `libomp` for OpenMP) |
| SOFA | release zip `SOFA_v<ver>_Win64.zip` | release zip `SOFA_v<ver>_Linux_Python3.10.zip` | release zip `SOFA_v<ver>_MacOS.zip` (arm64) |
| GMSH | built from source with MSVC (the SDK is MinGW) | SDK tgz from gmsh.info | SDK tgz `gmsh-<ver>-MacOSARM-sdk.tgz` |
| fTetWild | git checkout of `wildmeshing/fTetWild` (default branch) | same | same |

Each platform workflow updates the QtmGLViewer submodule to the latest `main` and logs
its commit. Builds of the same QTetraMesher commit can therefore use different viewer
commits. A normal recursive clone uses the recorded submodule commit; run
`git submodule update --init --remote -- QtmGLViewer` to update it to `main`.

Versions are set in the `env:` block at the top of each workflow (`SOFA_VERSION`,
`GMSH_VERSION`). To update a library, change the version there and run the workflow.
To pin fTetWild, add `ref: <commit or tag>` to its checkout step.

Caches (`actions/cache`): vcpkg binaries (Windows), SOFA and GMSH downloads, and Qt. The
first run is slow, later runs reuse them. A cache is renewed when its key changes, e.g.
when a version number changes. Old caches can be deleted in Actions, **Caches**.

## Build and packaging

### Windows

1. Configures with the Visual Studio 2022 generator and builds `MinSizeRel`
   (`BUILD_CONFIG`).
2. `collect_portable.ps1` creates the portable folder (reads the dependency paths from
   `CMakeCache.txt`). The smoke test is skipped because the runner has no desktop.
3. `build_installer.ps1 -SkipCollect` compiles the Inno Setup installer.
4. The portable zip, the installer and `SHA256SUMS-windows.txt` (checksums of both) are
   written to `zz_installer_windows/`:
   `QTetraMesher_Win64_<version><suffix>_portable.zip` and
   `QTetraMesher_Setup_<version><suffix>.exe`. The artifact is named
   `QTetraMesher-windows-<version><suffix>`.

When started manually, the Windows workflow asks for two optional inputs:

| Input | Effect |
| --- | --- |
| `version` | Version in the file names, the installer and the app's About dialog (`QTM_VERSION_OVERRIDE`), e.g. `0.8.6-rc1`. Empty: the version from `CMakeLists.txt` (including `QTM_VERSION_SUFFIX`). |
| `suffix` | Appended to the version in the file names only, e.g. `_test`. |

Both may only contain letters, digits, `.`, `_` and `-`. CI builds use the version from
`CMakeLists.txt` and no suffix.

### Linux

1. Builds `Release` with fTetWild.
2. `zz_linux_packaging/build_appimage.sh` creates the AppImage with `linuxdeploy`;
   `SOFA_LIBS_PATH` is set to the SOFA `lib` folder.
3. `SHA256SUMS-linux.txt` holds the checksum of the AppImage.

Ubuntu 22.04 is used on purpose: an AppImage only runs on systems with the same or a newer
glibc than the build machine.

### macOS (Apple Silicon M5/M6)

1. Builds `Release` for `arm64` with `-mcpu=apple-m5` (input `cpu` of a manual run). If
   the runner's clang does not know the CPU, `apple-m4` is used with a warning; both run
   on M5 and M6. The binaries may crash on older chips (M1-M3) with illegal instructions,
   so they cannot be tested on the (M1) runner.
2. The deployment target is macOS 26 (`MACOSX_DEPLOYMENT_TARGET`), the system M5 Macs ship
   with; the Homebrew libraries of the runner require it as well.
3. `zz_macos_packaging/build_macos_app.sh` creates `QTetraMesher.app` with `macdeployqt`
   (Qt, SOFA, GMSH and Homebrew libraries inside the bundle), fails if a library outside
   the bundle is still referenced, signs it ad-hoc and writes the dmg.
4. `SHA256SUMS-macos.txt` holds the checksum of the dmg.

The app is not notarized. After copying it to Applications, users remove the quarantine
flag once: `xattr -dr com.apple.quarantine /Applications/QTetraMesher.app` (or right-click,
**Open**, and confirm in System Settings, **Privacy & Security**).

## Making a release

1. Update the version in `project(QTetraMesher VERSION x.y.z)` in `CMakeLists.txt` and
   commit. For a pre-release, set `QTM_VERSION_SUFFIX` right below it, e.g.
   `set(QTM_VERSION_SUFFIX "_RC1")` gives `x.y.z_RC1` in the app and all file names
   (`project()` itself only accepts numbers). Set it back to `""` for the final release.
2. Push the commit (or start **CI** manually on `main`) and wait until the run is green.
3. Download the artifacts at the bottom of the run page (kept for 90 days by default) and
   test them.
4. Create the release on GitHub (Releases, **Draft a new release**, new tag e.g.
   `v0.8.6`) and attach the Windows zip and installer, the AppImage, the macOS dmg and
   the three `SHA256SUMS-*.txt` files.

## Troubleshooting

Read the log of the failed step in the run.

- **SOFA download fails (404):** check the asset file name on the SOFA release page and
  adjust the URL in the download step.
- **`Sofa.Config` not found:** the extracted SOFA folder layout differs from what the
  Configure step expects. The step uses the first folder inside `deps/sofa` as
  `SOFA_INSTALL_DIR`; it must contain `lib/cmake/Sofa.Config`.
- **"fTetWild module enabled" missing in the configure log:** fTetWild is skipped with a
  warning when a requirement is missing, mostly GMP. Pass `-DGMP_INCLUDE_DIRS` and
  `-DGMP_LIBRARIES` to CMake.
- **"Unresolved DLLs" warning in the Windows packaging step:** a dependency DLL was not
  found by `collect_portable.ps1`.
- **linuxdeploy aborts on a missing library:** install the package that provides it in the
  "System packages" step.
- **"Not bundled" or "Missing" in the macOS packaging step:** `macdeployqt` could not
  resolve a library; add its folder as `-libpath` in `build_macos_app.sh`.
- **A stale dependency after a change:** delete the cache in Actions, **Caches**, and
  re-run.

## Windows security warnings

The binaries are not code-signed, so SmartScreen may warn on download. The checksum files
let users verify the download. Users can right-click the zip or installer, choose
Properties, and tick **Unblock** before extracting or running it.
