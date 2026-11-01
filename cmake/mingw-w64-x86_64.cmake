# Toolchain para cruzar a Windows 64 bits con MinGW-w64.
# Uso: cmake -DCMAKE_TOOLCHAIN_FILE=cmake/mingw-w64-x86_64.cmake -B build-windows

set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_PROCESSOR x86_64)
set(CMAKE_C_COMPILER x86_64-w64-mingw32-gcc)
set(CMAKE_CXX_COMPILER x86_64-w64-mingw32-g++)
set(CMAKE_RC_COMPILER x86_64-w64-mingw32-windres)

set(CMAKE_FIND_ROOT_PATH /usr/x86_64-w64-mingw32 $ENV{QT_PATH})
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE BOTH)

# Hilos POSIX por defecto (std::thread, std::mutex, …)
set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -pthread")

# AUTOMOC/AUTOUIC/AUTORCC usan los moc del host: los .exe de Windows no
# pueden ejecutarse aquí para generar el código.
set(CMAKE_AUTOMOC_EXECUTABLE /usr/lib/qt6/libexec/moc)
set(CMAKE_AUTOUIC_EXECUTABLE /usr/lib/qt6/libexec/uic)
set(CMAKE_AUTORCC_EXECUTABLE /usr/lib/qt6/libexec/rcc)
