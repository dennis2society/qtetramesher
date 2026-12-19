# QTetraMesher

This is a tetrahedral mesh generator for Windows and Linux that combines multiple tetrahedra generation algorithms in a Qt6 GUI.
<p align="center">
  <a href="QTetraMesher_0_8_5_Windows_ftetwild.jpg"><img src="QTetraMesher_0_8_5_Windows_ftetwild.jpg" alt="ScreenShot (Windows, fTetWild)" width="30%"></a>
  <a href="QTetraMesher_0_8_5_Linux_GIsoStuffing.jpg"><img src="QTetraMesher_0_8_5_Linux_GIsoStuffing.jpg" alt="ScreenShot (Linux, Generic Isosurface Stuffing)" width="31%"></a>
  <a href="QTetraMesher_0_8_5_Windows_VM.jpg"><img src="QTetraMesher_0_8_5_Windows_VM.jpg" alt="ScreenShot (Windows 11 VM, GMSH)" width="35%"></a>
</p>


<b>The following algorithms are supported in this project</b> (most of them as 3rd party libraries):
* [SOFA TetraStuffing](https://www.sofa-framework.org/): isosurface stuffing from the SOFA Framework, based on [Shewchuk's Isosurface Stuffing](http://www.cs.berkeley.edu/~jrs/papers/stuffing.pdf)
* [CGAL Tetrahedralize](https://www.cgal.org/): Delaunay refinement of the surface mesh with the CGAL Mesh_3 package
* <b>Generic Isosurface Stuffing</b>: this project's own implementation of [Labelle and Shewchuk's Isosurface Stuffing](http://www.cs.berkeley.edu/~jrs/papers/stuffing.pdf) (SIGGRAPH 2007), with optional graded tetrahedra
* [Tetgen](https://wias-berlin.de/software/index.jsp?id=TetGen&lang=1): constrained Delaunay tetrahedralization
* [GMSH](https://gmsh.info/): tetrahedral meshing with the GMSH library
* [fTetWild](https://github.com/wildmeshing/fTetWild): robust tetrahedralization of imperfect surfaces (built by default, `QTM_WITH_FTETWILD=ON`, skipped if fTetWild is not found)

<b>Surface mesh repair:</b>
* Basic repair on load (duplicate vertices, degenerate/duplicate triangles, orientation, simple holes)
* Surface Repair with [geogram](https://github.com/BrunoLevy/geogram): non-manifold edges, small parts, holes, self-intersections (keeps the outer hull) and optional isotropic remeshing

<b>Dependencies:</b>
* Qt6, CGAL (with Boost, GMP, MPFR), assimp, SOFA Framework, GMSH (SDK)
* [geogram](https://github.com/BrunoLevy/geogram) 1.9.6 (BSD 3-clause): downloaded and built as a shared library by CMake (FetchContent), used by the surface repair and by fTetWild. A system installation of geogram is not used.
* fTetWild sources (`FTETWILD_SOURCE_DIR`, default `/opt/ftetwild_git` or `D:/devel/ftetwild_git`); its other dependencies (libigl, Eigen, oneTBB, spdlog, fmt) are downloaded by CMake

<b>Supported surface mesh formats (Load Surface Mesh / Export Surface):</b>
* OBJ (`*.obj`), STL (`*.stl`), PLY (`*.ply`), 3DS (`*.3ds`), Collada (`*.dae`): load and export
* OFF (`*.off`), AC3D (`*.ac`): load only

<b>Export options:</b>
* Export Surface: surface mesh as OBJ, STL, Collada, 3DS or PLY, chosen by the file extension
* Export GMSH: tetrahedral mesh as `*.msh` file
* Export Tetgen: tetrahedral mesh as `*.node` and `*.ele` pair with the same base name

History + usage instructions: https://qtm.dennis2society.de

<b>Build instructions (Linux):</b> https://qtm.dennis2society.de/#Build

## Disclaimer
As of version 0.8.5 this project contains at least some AI generated code (Github Copilot, Claude Haiku/Sonnet/Opus 5.5).<br />
This includes the windows CI workflow, packaging (portable + setup for Windows, AppImage for Linux), improvements to GenericIsosurfaceStuffing (more aggressive
grading, better surface approximation, performance optimization), the QtmGLViewer library and the GL UI overlay output (mesh quality, progress indicator, etc.).
I have thoroughly looked through the generated code, thrown another model at it to check for risks and things look plausible and work as expected.

## Changelog
### 0.8.6
Includes the 0.8.6_RC1 changes:

* Rotate and scale surface meshes before tetrahedralization, with scaling on the GPU.
* Show tetrahedral mesh quality and tetrahedralization output in the viewer overlay.
* Improved Generic Isosurface Stuffing grading, initial cell size estimation and speed.
* Remember the last tetrahedralization method.
* Import and export GMSH files using the GMSH library (format 4.1 and 2.2); load
  GMSH files in a background job.
* Use a Mobius strip as the default model, and add recent files and View menu shortcuts.
* Fixed fTetWild tetrahedron orientation and binary artifact naming.
* Added Windows portable ZIP and installer workflows and a Linux AppImage workflow.

Since RC1:

* Added constrained Delaunay tetrahedralization (CDT).
* Added geogram-based surface repair and optional remeshing, improved surface export
  after repair, and improved GMSH robustness.
* Added transparency controls for solid surface meshes.
* Enabled fTetWild by default on Windows, and use one shared geogram library for
  surface repair and fTetWild.
* Moved QtmGLViewer to its own repository and integrated it as a submodule.
* Added macOS Apple Silicon builds and improved the Linux and Windows build workflows
  and artifact naming.
* Added the squid model for testing performance on large and small structures.

### 0.8.6_RC1 - 2026-10-25
This is an exercise release to test making binary releases from Github workflows.
I have also thrown more Copilot assistance at the project to see how fast it can improve things.

* <b>New features:</b>
  - Surface meshes can be rotated and scaled before tetrahedralization, with the scaling applied on the GPU.
  - Surface repair with geogram (self-intersections, non-manifold edges, small parts, holes, optional remeshing). geogram is now one shared library also used by fTetWild.
  - fTetWild is built by default on Windows too.
  - Tetrahedral meshes get a quality overlay and the tetra generation output is shown as an overlay in the viewer.
  - Improved surface mesh repair using Geogram's remeshing
  - Generic Isosurface Stuffing has better grading controls, a better initial cell size estimation and runs faster.
  - The last used tetrahedralization method is remembered between sessions.
  - GMSH `*.msh` import and export now use the GMSH library, with export to file format 4.1 and 2.2.
  - GMSH files are loaded in a background job.
  - The default model is now a Mobius strip instead of the spiral.
  - Added a recent files entry and keyboard shortcuts in the View menu.
* <b>Fixes:</b>
  - Fixed the fTetWild tetrahedra orientation.
  - Fixed the naming of the output artifacts (better version naming).
* <b>Binary builds:</b>
  - Windows (x64, portable ZIP and InnoSetup installer) is now built in a GitHub workflow with Qt 6.9.0 and Boost 1.74.0
  - Linux AppImage uses Qt 6.2.4, assimp 5.2.2, Boost 1.74.0, CGAL 5.4-1, glibc 2.43 (built on Ubuntu 22.04.05)

### 0.8.5 - 2026-10-17
* <b>New tetrahedralization methods:</b>
  - Custom GenericIsoSurfaceStuffing implementation with optional graded tetrahedra (results depend on mesh size and selected cell size) with no external dependencies
  - Improved Tetgen integration
  - GMSH integration (this one is very sensitive to surface mesh quality...)
  - ftetwild integration
* Surface mesh quality check (basic test for usage with Tetgen and GMSH)
* libQGLViewer replaced by the new lightweight QtmGLViewer (QOpenGLWidget, OpenGL 3.3 core profile, shaders and GPU buffers). Works natively in Wayland.
* Two lights (headlight and a softer light from above) for better shape perception
* Visualization options (colors, wireframe/solid options, surface mode, axis/grid/bbox) are saved and restored between sessions
  - Now with different surface/inside colors for tetra meshes
* Fixed: bounding box was not updated when the surface mesh was moved to the origin
* Robustness: failed or corrupt mesh files (surface, GMSH, Tetgen) are rejected with a message and keep the current mesh instead of crashing; Generate without a loaded surface no longer crashes; 
  failed tetrahedralization keeps the surface visible
* Fixed memory leaks (octree, file stream in the GMSH loader, Tetgen parameters)
* GMSH files must be ASCII MSH version 2 (version 4 files are now detected and reported)
* Tetrahedralization no longer blocks the UI: each method runs in a separate worker process and can be canceled (also when a method hangs); a crash in a method no longer takes down the program.   
  Octree generation and the surface check run in background threads. A progress indicator is shown in the viewer
* Fixed a bug in the cutplane rendering (initial slider values were not at 0 cutting off parts of the tetrahedra mesh)
* Improved surface mesh loading including optional basic mesh repair on load
* Better about and help dialog
* Added an application icon

## Binary Releases
* <b>Windows binary release</b> (x64, Release/MinSizeRel) (portable ZIP archive or InnoSetup installer on the Releases page):
  - Compiler: Visual Studio 2022 (17.14), MSVC 19.44
  - Qt 6.12.0
  - Boost 1.92.0
  - CGAL 6.2.1 (with GMP/MPFR from the CGAL auxiliary libraries)
  - assimp 6.0.5
  - SOFA Framework 26.12.99
  - GMSH 4.15.2
  - fTetWild (git 8118f81, 2026-09-23) with oneTBB 2022.2.0, geogram 1.9.6, libigl 2.6.0, Eigen 3.4.0, spdlog 1.15.3 and fmt 11.2.0 (all statically linked except TBB)
* <b>Linux AppImage</b>
  - Qt 6.11.2
  - Boost 1.74.0
  - CGAL 6.2.1 (with GMP/MPFR from the CGAL auxiliary libraries)
  - assimp 6.0.5
  - SOFA Framework 26.12.99
  - GMSH 4.15.2
  - fTetWild (git 8118f81, 2026-09-23) with oneTBB 2022.2.0, geogram 1.9.6, libigl 2.6.0, Eigen 3.4.0, spdlog 1.15.3 and fmt 11.2.0 (all statically linked except TBB)

### 0.8.4 - 2025-04-06
* <b>Complete UI rework!</b> Bye bye *.ui files, all UI stuff is done in code because I can. And some things are incredibly tedious to do in the Qt Designer...
* Tetrameshing Options are now in the main UI instead of popup windows
* Qt6 build on Windows and at least some Linuxes
* Cutplanes in 6 directions to inspect inside mesh quality
* Windows binary release:
  - VS 2022, x64
  - Qt 6.9.0
  - assimp 5.4
  - Sofa Framework (git pull 2025-04-05)
  - boost 1.87.0

### 0.8.3 - 2023-12-16
 
 <b>Updated Windows binary build (Visual Studio 2019 Community, x64)</b>
 * Download: https://github.com/dennis2society/qtetramesher/releases/tag/0.8.3_win64_VS2019
 * Qt 5.15.2
 * CGAL 5.6, https://www.cgal.org/download.html
 * Boost 1.83.0, https://www.boost.org/users/download/
 * QGLViewer 2.9.1, https://github.com/GillesDebunne/libQGLViewer
 * SOFA Framework (git checkout 2023-12-15), https://github.com/sofa-framework/sofa
 * Assimp - Asset Importer Library (git checkout 2023-10-15), https://github.com/assimp/assimp
 * I hate how big the zip file is (30 MB, 80 MB extracted...), but at least it comes with a ~30MB SW OpenGL library added automatically by the Qt deployment script.
 
 <b>Functional updates:</b>
 * Full CMake build! All projects can now be built with CMake. (Pretty easy on Linux, but a PITA on Windows...)
 * Significantly improved mesh surface mesh loading + speed:
 * Replaced old trimesh2 C library with Assimp library
 * New mesh formats available for import
 * Fixed surface normal generation (damn.. the old one was so slow...)
 * libQGLViewer is now included in the repo and not required as an external dependency anymore

### 0.8.2 - 2018-05-27
 * Updated Windows binary build (Visual Studio 2015, x64)
   * Qt5.10.1
   * CGAL 4.12 (built with Eigen3)
   * Boost 1.64
   * SOFA 17.12
   * https://github.com/dennis2society/qtetramesher/releases/tag/0.8.2_win64_vs2015
 * Binary release for Ubuntu 18.04 x64 (The release README.txt explains which libraries must be installed via apt)
   * https://github.com/dennis2society/qtetramesher/releases/tag/0.8.2_Ubuntu_18.04_x64

### 0.8.1 (Source only) - 2015-12-06
 * Migration to Github due to cancellation of Google Code

### 0.8.1 - some day in 2013... (Googlecode's history is lost)
 * Drag & Drop supported mesh files on the main window to open files.
 * Octree generation and visualization as a preparation for own Isosurface Stuffing implementation.

## License

This program is free software: you can redistribute it and/or modify it 
under the terms of the GNU General Public License as published by the Free 
Software Foundation, either version 3 of the License, or (at your option) any 
later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program.  If not, see here: http://www.gnu.org/licenses/gpl.html

Copyright (C) 2013-2026 Dennis Luebke, qtm (at) dennis2society.de
