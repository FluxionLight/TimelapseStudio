# Third-party notices

Timelapse Studio 0.2.0 is a native C++ / Qt Windows application. Its application source is included in `src/`; Windows SDK APIs provide capture and device access. It does not load OBS libraries or alter the OBS installation.

The original application code and assets are licensed under the MIT License; see `LICENSE`. Third-party components retain their respective licenses described below.

## Qt 6.11.1

Qt Core, GUI, Widgets, SVG and their plugin DLLs are dynamically linked. The supplied binaries were copied unchanged from the Qt runtime in the local OBS distribution. Qt is available under the LGPL v3 and other applicable licenses; see `licenses/Qt-LGPL-3.0.txt` and `licenses/Qt-GPL-3.0.txt`, plus the upstream module notices. Users may replace the dynamically linked Qt libraries with compatible builds, including for debugging modifications.

- Project and licensing: https://www.qt.io/licensing/open-source-lgpl-obligations
- Exact release source archives and module notices: https://download.qt.io/archive/qt/6.11/6.11.1/
- Development SDK download used by this build: see `build-deps/SOURCE.txt`.

## FFmpeg 9.0.2 essentials build by Gyan

`tools/ffmpeg.exe` is an unmodified, separate executable launched through standard input. This build enables GPL and version 3, including libx264 and other third-party libraries. See `licenses/FFmpeg-GPLv3.txt`. Its version and complete configuration can be printed with `tools/ffmpeg.exe -version`.

- Distributor and source/build information: https://www.gyan.dev/ffmpeg/builds/
- Original download URL and archive checksum: `tools/SOURCE.txt`
- FFmpeg project / license information: https://ffmpeg.org/legal.html
- FFmpeg 9.0.2 upstream sources: https://ffmpeg.org/releases/ffmpeg-9.0.2.tar.xz
- Build recipes and dependency source references: consult the Gyan distributor's build information for the exact corresponding build recipe and dependencies.

The external libraries retain their respective copyrights and licenses. The notices and links above document the local dependency origin; anyone redistributing the bundle must also fulfill the corresponding source and notice requirements for the particular binary build they distribute.
