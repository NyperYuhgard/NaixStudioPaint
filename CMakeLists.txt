cmake_minimum_required(VERSION 3.16)

project(NaixStudioPaint VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)

find_package(Qt6 REQUIRED COMPONENTS Widgets Gui OpenGLWidgets)

# OpenGL/GLX solo se usan en Linux para forzar render por software (CPU) al
# iniciar cuando el usuario selecciona CPU. Si no está disponible, el programa
# igual compila y el toggle se ignora.
find_package(OpenGL QUIET)

set(SOURCES
    src/main.cpp
    src/core/Document.cpp
    src/core/Layer.cpp
    src/core/BrushSettings.cpp
    src/canvas/CanvasWidget.cpp
    src/canvas/StrokeRenderer.cpp
    src/canvas/StrokeSmoother.cpp
    src/canvas/SymmetrySettings.cpp
    src/canvas/PerspectiveGuide.cpp
    src/tools/ToolManager.cpp
    src/tools/BrushTool.cpp
    src/tools/EraserTool.cpp
    src/tools/FillTool.cpp
    src/tools/SelectTool.cpp
    src/tools/EyedropperTool.cpp
    src/tools/HandTool.cpp
    src/tools/ZoomTool.cpp
    src/tools/GradientTool.cpp
    src/tools/MagicWandTool.cpp
    src/tools/SmudgeTool.cpp
    src/tools/LassoTool.cpp
    src/tools/LiquifyTool.cpp
    src/tools/PenTool.cpp
    src/tools/CloneStampTool.cpp
    src/tools/MoveTool.cpp
    src/tools/TextTool.cpp
    src/ui/MainWindow.cpp
    src/ui/CarbonPaperOverlay.cpp
    src/ui/LayerDock.cpp
    src/ui/AnimationDock.cpp
    src/ui/ColorDock.cpp
    src/ui/GuideDock.cpp
    src/ui/BrushOptionsBar.cpp
    src/ui/MagicWandDock.cpp
    src/ui/RadialMenu.cpp
    src/ui/PreferencesDialog.cpp
    src/ui/NewDocumentDialog.cpp
    src/io/ProjectIO.cpp
    src/io/KraReader.cpp
    src/io/ClipReader.cpp
    src/io/SqliteFile.cpp
    src/io/ZipArchive.cpp
    src/io/GifWriter.cpp
    src/io/GifReader.cpp
    src/io/VideoExporter.cpp
    third_party/miniz/miniz.c
    third_party/miniz/miniz_tdef.c
    third_party/miniz/miniz_tinfl.c
    third_party/miniz/miniz_zip.c
)

set(HEADERS
    src/core/Document.h
    src/core/Layer.h
    src/core/BrushSettings.h
    src/core/ColorUtils.h
    src/canvas/CanvasWidget.h
    src/canvas/StrokeRenderer.h
    src/canvas/StrokeSmoother.h
    src/canvas/SymmetrySettings.h
    src/canvas/PerspectiveGuide.h
    src/tools/Tool.h
    src/tools/ToolManager.h
    src/tools/SoftMask.h
    src/tools/BrushTool.h
    src/tools/EraserTool.h
    src/tools/FillTool.h
    src/tools/SelectTool.h
    src/tools/EyedropperTool.h
    src/tools/HandTool.h
    src/tools/ZoomTool.h
    src/tools/GradientTool.h
    src/tools/MagicWandTool.h
    src/tools/SmudgeTool.h
    src/tools/LassoTool.h
    src/tools/LiquifyTool.h
    src/tools/PenTool.h
    src/tools/CloneStampTool.h
    src/tools/MoveTool.h
    src/tools/TextTool.h
    src/ui/MainWindow.h
    src/ui/CarbonPaperOverlay.h
    src/ui/LayerDock.h
    src/ui/AnimationDock.h
    src/ui/ColorDock.h
    src/ui/GuideDock.h
    src/ui/BrushOptionsBar.h
    src/ui/MagicWandDock.h
    src/ui/RadialMenu.h
    src/ui/PreferencesDialog.h
    src/ui/NewDocumentDialog.h
    src/ui/Icons.h
    src/io/ProjectIO.h
    src/io/KraReader.h
    src/io/ClipReader.h
    src/io/SqliteFile.h
    src/io/ZipArchive.h
    src/io/GifWriter.h
    src/io/GifReader.h
    src/io/VideoExporter.h
    third_party/miniz/miniz.h
)

set(APP_RESOURCES icons.qrc resources/app.qrc)

if(WIN32)
    list(APPEND APP_RESOURCES resources/naixstudiopaint.rc)
endif()

add_executable(NaixStudioPaint ${SOURCES} ${HEADERS} ${APP_RESOURCES})

target_include_directories(NaixStudioPaint PRIVATE src third_party)


set_source_files_properties(
    third_party/miniz/miniz.c
    third_party/miniz/miniz_tdef.c
    third_party/miniz/miniz_tinfl.c
    third_party/miniz/miniz_zip.c
    PROPERTIES COMPILE_FLAGS "-w")

target_link_libraries(NaixStudioPaint PRIVATE Qt6::Core Qt6::Gui Qt6::Widgets Qt6::OpenGLWidgets)

if(UNIX AND NOT APPLE AND OpenGL_FOUND AND TARGET OpenGL::GLX)
    target_link_libraries(NaixStudioPaint PRIVATE OpenGL::GLX)
    target_compile_definitions(NaixStudioPaint PRIVATE NSP_HAS_GLX=1)
endif()

set_target_properties(NaixStudioPaint PROPERTIES
    WIN32_EXECUTABLE FALSE
)

install(TARGETS NaixStudioPaint RUNTIME DESTINATION bin)

# Icono/desktop para Linux (también útil al empaquetar como AppImage).
if(UNIX AND NOT APPLE)
    install(FILES resources/naixstudiopaint.desktop
        DESTINATION share/applications)
    install(FILES resources/nyx.png
        DESTINATION share/icons/hicolor/512x512/apps
        RENAME naixstudiopaint.png)
endif()
