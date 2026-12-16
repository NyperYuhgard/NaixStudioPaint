#!/usr/bin/env bash
# Empaqueta NaixStudioPaint como AppImage (x86_64).
#
# Requisitos: wget o curl, cmake, make/ninja (build ya hecho o se compila aquí).
# El script descarga linuxdeploy, linuxdeploy-plugin-qt y appimagetool si no
# están en PATH ni en tools/appimage/.
#
# Uso:
#   ./package-appimage.sh            # build (si falta) + empaquetado
#   ./package-appimage.sh --clean    # limpia build-appimage/ y dist AppImage
#
# Variables opcionales:
#   QMAKE=/ruta/a/qmake6   (por defecto detecta qmake6/qmake-qt6/qmake)
#   NO_BUILD=1             (no recompila; usa build/ existente)

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
BUILD_DIR="${SCRIPT_DIR}/build"
APP_BUILD_DIR="${SCRIPT_DIR}/build-appimage"
APPDIR="${APP_BUILD_DIR}/AppDir"
TOOLS_DIR="${SCRIPT_DIR}/tools/appimage"
DIST_DIR="${SCRIPT_DIR}/dist"
VERSION="${VERSION:-0.1.0}"

if [[ "${1:-}" == "--clean" ]]; then
    echo "Limpiando artefactos de AppImage..."
    rm -rf "${APP_BUILD_DIR}" "${DIST_DIR}"
    echo "Listo."
    exit 0
fi

mkdir -p "${TOOLS_DIR}" "${DIST_DIR}" "${APP_BUILD_DIR}"

download() {
    local url="$1" dest="$2"
    if [[ -f "$dest" ]]; then
        chmod +x "$dest"
        return 0
    fi
    echo "Descargando $(basename "$dest")..."
    if command -v wget >/dev/null 2>&1; then
        wget -q --show-progress -O "$dest" "$url"
    elif command -v curl >/dev/null 2>&1; then
        curl -L --fail -o "$dest" "$url"
    else
        echo "ERROR: necesitas wget o curl para descargar herramientas." >&2
        exit 1
    fi
    chmod +x "$dest"
}

# Herramientas (usa las del sistema si existen; si no, descarga a tools/appimage/)
LINUXDEPLOY="${LINUXDEPLOY:-$(command -v linuxdeploy 2>/dev/null || true)}"
LINUXDEPLOY_QT="${LINUXDEPLOY_QT:-$(command -v linuxdeploy-plugin-qt 2>/dev/null || true)}"
APPIMAGETOOL="${APPIMAGETOOL:-$(command -v appimagetool 2>/dev/null || true)}"

if [[ -z "$LINUXDEPLOY" ]]; then
    download "https://github.com/linuxdeploy/linuxdeploy/releases/download/continuous/linuxdeploy-x86_64.AppImage" \
        "${TOOLS_DIR}/linuxdeploy-x86_64.AppImage"
    LINUXDEPLOY="${TOOLS_DIR}/linuxdeploy-x86_64.AppImage"
fi
if [[ -z "$LINUXDEPLOY_QT" ]]; then
    download "https://github.com/linuxdeploy/linuxdeploy-plugin-qt/releases/download/continuous/linuxdeploy-plugin-qt-x86_64.AppImage" \
        "${TOOLS_DIR}/linuxdeploy-plugin-qt-x86_64.AppImage"
    LINUXDEPLOY_QT="${TOOLS_DIR}/linuxdeploy-plugin-qt-x86_64.AppImage"
fi
if [[ -z "$APPIMAGETOOL" ]]; then
    download "https://github.com/AppImage/appimagetool/releases/download/continuous/appimagetool-x86_64.AppImage" \
        "${TOOLS_DIR}/appimagetool-x86_64.AppImage"
    APPIMAGETOOL="${TOOLS_DIR}/appimagetool-x86_64.AppImage"
fi

# Asegurar que linuxdeploy encuentre el plugin/appimagetool (mismo dir en PATH)
export PATH="${TOOLS_DIR}:$(dirname "$LINUXDEPLOY"):$(dirname "$LINUXDEPLOY_QT"):$(dirname "$APPIMAGETOOL"):${PATH}"

# QMake para linuxdeploy-plugin-qt
if [[ -z "${QMAKE:-}" ]]; then
    QMAKE="$(command -v qmake6 qmake-qt6 qmake 2>/dev/null | head -1 || true)"
fi
if [[ -z "$QMAKE" ]]; then
    echo "ERROR: no se encontró qmake (qmake6/qmake-qt6/qmake). Instala Qt dev tools o exporta QMAKE=..." >&2
    exit 1
fi
export QMAKE

# Compatibilidad: AppImages en sistemas sin FUSE/libfuse2
export APPIMAGE_EXTRACT_AND_RUN="${APPIMAGE_EXTRACT_AND_RUN:-1}"

echo "=== NaixStudioPaint: empaquetado AppImage ==="
echo "Version: ${VERSION}"
echo "QMAKE:   ${QMAKE}"
echo "linuxdeploy: ${LINUXDEPLOY}"
echo "plugin-qt:   ${LINUXDEPLOY_QT}"
echo "appimagetool:${APPIMAGETOOL}"

if [[ "${NO_BUILD:-0}" != "1" ]]; then
    echo ""
    echo "=== Compilando (Release) ==="
    cmake -S "${SCRIPT_DIR}" -B "${BUILD_DIR}" -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr
    cmake --build "${BUILD_DIR}" -j"${JOBS:-2}"
else
    echo ""
    echo "=== Saltando build (NO_BUILD=1) ==="
fi

if [[ ! -x "${BUILD_DIR}/NaixStudioPaint" ]]; then
    echo "ERROR: no existe ${BUILD_DIR}/NaixStudioPaint. Compila primero." >&2
    exit 1
fi

echo ""
echo "=== Instalando en AppDir ==="
rm -rf "${APPDIR}"
DESTDIR="${APPDIR}" cmake --install "${BUILD_DIR}" --prefix /usr

DESKTOP="${APPDIR}/usr/share/applications/naixstudiopaint.desktop"
ICON="${APPDIR}/usr/share/icons/hicolor/512x512/apps/naixstudiopaint.png"

if [[ ! -f "$DESKTOP" ]]; then
    echo "ERROR: falta desktop file en AppDir: $DESKTOP" >&2
    exit 1
fi
if [[ ! -f "$ICON" ]]; then
    echo "ERROR: falta icono en AppDir: $ICON" >&2
    exit 1
fi

# linuxdeploy exige el icono también en la raíz del AppDir en algunos flujos
cp -f "$ICON" "${APPDIR}/naixstudiopaint.png"
# y el desktop accesible (linuxdeploy lo toma por -d, pero lo dejamos por compatibilidad)
cp -f "$DESKTOP" "${APPDIR}/naixstudiopaint.desktop"

echo ""
echo "=== Creando AppImage ==="
export LINUXDEPLOY_OUTPUT_VERSION="${VERSION}"
export OUTPUT="${DIST_DIR}/NaixStudioPaint-${VERSION}-x86_64.AppImage"

"${LINUXDEPLOY}" \
    --appdir "${APPDIR}" \
    --executable "${APPDIR}/usr/bin/NaixStudioPaint" \
    --desktop-file "${DESKTOP}" \
    --icon-file "${ICON}" \
    --plugin qt \
    --output appimage

# linuxdeploy puede nombrar el archivo según su convención; normalizamos si hace falta
if [[ ! -f "${OUTPUT}" ]]; then
    FOUND="$(ls -1t "${DIST_DIR}"/NaixStudioPaint*.AppImage "${SCRIPT_DIR}"/NaixStudioPaint*.AppImage 2>/dev/null | head -1 || true)"
    if [[ -n "${FOUND}" && "${FOUND}" != "${OUTPUT}" ]]; then
        mv -f "${FOUND}" "${OUTPUT}"
    fi
fi

echo ""
echo "=== Listo ==="
ls -lh "${DIST_DIR}"/*.AppImage 2>/dev/null || ls -lh NaixStudioPaint*.AppImage 2>/dev/null || true
echo ""
echo "AppImage generado en: ${DIST_DIR}/"
