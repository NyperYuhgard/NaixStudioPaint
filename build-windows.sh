#!/bin/bash
# Cruzada de NaixStudioPaint a Windows con MinGW-w64.
#
# Requiere g++-mingw-w64-x86-64 y un Qt6 compilado para MinGW. El mío vive
# en el disco de las librerías (QT_DIR abajo); con QT_PATH se pisa la ruta
# sin tocar el script.
#
# Uso: ./build-windows.sh [--clean]

set -e

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
BUILD_DIR="${SCRIPT_DIR}/build-windows"

# Qt6 para MinGW — editar aquí o pasar QT_PATH por entorno
QT_DIR="${QT_PATH:-/media/nyper/FuckYouMS/Linux-Libraries/qt6-mingw/6.8.2/mingw_64}"

echo "=== NaixStudioPaint: compilación Windows ==="
echo "Directorio de build: ${BUILD_DIR}"

if ! command -v x86_64-w64-mingw32-g++ &>/dev/null; then
    echo "ERROR: no encuentro x86_64-w64-mingw32-g++."
    echo "Instalalo con: sudo apt install g++-mingw-w64-x86-64"
    exit 1
fi

echo "MinGW: $(x86_64-w64-mingw32-g++ --version | head -1)"

if [ ! -d "$QT_DIR" ]; then
    echo ""
    echo "ERROR: no hay Qt6 para MinGW en: $QT_DIR"
    echo ""
    echo "Baja el instalador de Qt (https://www.qt.io/download-qt-installer),"
    echo "marca Qt 6.8.2 -> MinGW 11.2.0 64-bit y luego:"
    echo "  export QT_PATH=/ruta/al/Qt/6.8.2/mingw_64"
    echo "  ./build-windows.sh"
    exit 1
fi

echo "Qt6: ${QT_DIR}"

if [ "$1" = "--clean" ]; then
    echo "Limpiando el directorio de build..."
    rm -rf "${BUILD_DIR}"
fi

echo ""
echo "=== Configurando ==="
cmake -DCMAKE_TOOLCHAIN_FILE="${SCRIPT_DIR}/cmake/mingw-w64-x86_64.cmake" \
      -DCMAKE_PREFIX_PATH="${QT_DIR}" \
      -DCMAKE_BUILD_TYPE=Release \
      -B "${BUILD_DIR}" \
      -S "${SCRIPT_DIR}"

echo ""
echo "=== Compilando ==="
cmake --build "${BUILD_DIR}" -j2

echo ""
echo "=== Terminado ==="
echo "Resultado: ${BUILD_DIR}/NaixStudioPaint.exe"
echo ""
echo "Para ejecutarlo en Windows hacen falta estas DLL de ${QT_DIR}/bin/:"
echo "  Qt6Core.dll Qt6Gui.dll Qt6Widgets.dll"
echo "  libgcc_s_seh-1.dll libstdc++-6.dll libwinpthread-1.dll"
echo ""
echo "O pasa windeployqt y te empaqueta todo:"
echo "  ${QT_DIR}/../../../Tools/mingw1120_64/bin/windeployqt ${BUILD_DIR}/NaixStudioPaint.exe"
