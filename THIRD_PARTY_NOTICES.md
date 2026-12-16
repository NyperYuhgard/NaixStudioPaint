# Third-Party Notices

This document lists third-party software/components that NaixStudioPaint uses or
may bundle/distribute. It is provided for attribution and license clarity.

NaixStudioPaint's own source code is licensed under PolyForm Noncommercial
License 1.0.0 (see `LICENSE`). Third-party components remain under their own
licenses.

## Qt 6 (runtime/framework dependency)

Used components (linked by the project):
- Qt6::Core
- Qt6::Gui
- Qt6::Widgets
- Qt6::OpenGLWidgets

Website: https://www.qt.io/
Source code: https://www.qt.io/offline-installers / https://download.qt.io/

License: Qt 6 is available under multiple licensing options, including LGPLv3,
GPLv2/GPLv3, and commercial terms. NaixStudioPaint is intended to use Qt 6
modules under the LGPLv3 option as provided by the Qt distribution used to
build/run it.

When distributing binaries that include Qt libraries/plugins, you must comply
with the applicable Qt license terms (for LGPLv3 this includes, among other
things, providing the LGPL license text, preserving copyright notices, and
providing a way for users to obtain/replace the relevant Qt libraries and
corresponding source as required). Qt's license materials and source should be
referenced from the exact Qt version/distribution you ship.

## miniz (vendored source)

Location: `third_party/miniz/`
Used for: ZIP container handling and deflate/inflate functionality (e.g. `.nsp`
ZIP packaging and compressed data handling).

License: MIT license (permissive). The full license text and copyright notices
are in `third_party/miniz/LICENSE`.

Copyright (as stated in `third_party/miniz/LICENSE`):
- Copyright 2013-2014 RAD Game Tools and Valve Software
- Copyright 2010-2014 Rich Geldreich and Tenacious Software LLC

## OpenGL / GLX (platform graphics interfaces)

- OpenGL is used through Qt (`QOpenGLWidget`/Qt OpenGL stack) for the optional
  GPU canvas backend. No separate OpenGL library source is bundled by this
  project; it uses the platform/driver/OpenGL implementation provided by the
  system.
- On Linux, GLX may be linked/used when available for the software-rendering
  startup path (`OpenGL::GLX`, optional). This is provided by the system.

Relevant platform/driver components are subject to their own licenses/terms.

## FFmpeg (optional external tool, not bundled)

Used for: optional MP4 export (`src/io/VideoExporter.*`) by invoking an external
`ffmpeg` executable.

NaixStudioPaint does not bundle or link FFmpeg by default. Users may install
FFmpeg separately and/or configure its path in Preferences.

Website: https://ffmpeg.org/
License: depends on the FFmpeg build/distribution (LGPL/GPL configurations
exist). If you distribute FFmpeg alongside NaixStudioPaint, include the
appropriate FFmpeg license notices and comply with the license of that specific
build.

## Build/package tooling (not part of the application runtime)

The repository/scripts may reference build or packaging tools such as CMake,
MinGW-w64, linuxdeploy, linuxdeploy-plugin-qt, and appimagetool. These are
development/packaging tools and are not linked into the NaixStudioPaint binary.
If redistributed, they are subject to their own licenses.

## Notes for binary distributions

If you distribute a packaged build (e.g. Windows ZIP/installer or Linux
AppImage), that package may include third-party runtime components such as Qt
libraries/plugins and platform runtime libraries. Verify the exact contents of
the package and include all required license/notice files for those components.
