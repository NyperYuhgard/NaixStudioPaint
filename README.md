# NaixStudioPaint

Aplicación de dibujo para tableta gráfica, desarrollada en C++17 con Qt 6. El proyecto está en desarrollo activo y su formato nativo es `.nsp`.

## Funcionalidades

- Capas con opacidad, modos de mezcla, carpetas, visibilidad y bloqueo.
- Herramientas de dibujo y edición: pincel, borrador, relleno, degradado, pluma, tampón de clonar, difuminado, licuado, mover, selección (rectángulo, lazo y varita mágica), mano, zoom y cuentagotas.
- Guías de perspectiva y simetría, estabilizador de trazo y opciones de pincel.
- Animación por fotogramas: línea de tiempo, reproducción, papel cebolla y control de FPS/exposición.
- Exportación de animación a GIF, secuencia de PNG y MP4.

## Formatos

- **`.nsp`**: formato nativo del proyecto (contenedor ZIP con `project.json` y una imagen PNG por capa).
- **Apertura (experimental)**: `.kra` (Krita), `.clip` (CLIP STUDIO PAINT) y `.gif` animado.

Los archivos abiertos desde formatos experimentales se cargan como un documento nuevo, sin modificar el archivo original.

## Requisitos (Linux)

Para compilar en Debian/Ubuntu se necesitan un compilador C++17, CMake y las librerías de desarrollo de Qt 6:

```bash
sudo apt install cmake g++ make pkgconf qt6-base-dev qt6-svg-dev qt6-svg-plugins
```

- `qt6-svg-plugins` es necesario para que la interfaz cargue los iconos SVG.
- `ffmpeg` es opcional y solo se usa para exportar MP4. GIF y secuencia PNG no lo requieren.

## Compilación (Linux)

```bash
cmake -B build -S .
cmake --build build -j2
./build/NaixStudioPaint
```

Se recomienda `-j2` porque el enlace con Qt Widgets puede consumir bastante memoria.

## Compilación cruzada para Windows (MinGW)

El script `build-windows.sh` compila el proyecto desde Linux usando MinGW-w64 y una instalación de Qt 6 para MinGW.

Dependencias:

```bash
sudo apt install cmake g++-mingw-w64-x86-64
```

Compilación:

```bash
export QT_PATH=/ruta/al/Qt/6.8.2/mingw_64
./build-windows.sh
```

## Uso

```bash
./build/NaixStudioPaint [archivo]
```

Se puede abrir un archivo `.nsp` (o un formato compatible) desde la interfaz o pasándolo como argumento al iniciar.

## Limitaciones conocidas

- La apertura de `.kra`, `.clip` y `.gif` es experimental; algunos contenidos pueden no importarse por completo.
- La exportación a MP4 requiere `ffmpeg` instalado o configurado en Preferencias.

## Desarrollo honesto y con apoyo puntual de IA

Naix Studio Paint no es una herramienta de generación por IA ni un clon basado en IA. Si buscas una suite creativa centrada en generar imágenes con inteligencia artificial, este proyecto no va en esa dirección.

El programa está desarrollado principalmente en C y C++. La IA se ha utilizado como apoyo puntual —por ejemplo, para consultar documentación de Qt, resolver dudas técnicas concretas o ayudar a depurar bugs muy específicos— especialmente en áreas donde mi experiencia todavía está creciendo.

Cuando ese apoyo ha servido para proponer una solución, la reviso a mano, la entiendo, la adapto y la integro con criterio propio. Siempre busco contactar y consultar con profesionales o personas con más experiencia, y recurro a la IA únicamente cuando no están disponibles. Mi objetivo es aprender en el proceso y construir un programa sólido y humano, no depender de la IA para hacer el proyecto por mí.

Naix Studio Paint nace como un proyecto de pasatiempo y del deseo de entregar algo competente al público. Siempre se priorizará la calidad y la estabilidad antes que inflar el programa con funciones inestables. 

## Creditos

-Aodaruma:Creador de clipfile-rs que sirvio de referencia para poder implementar la lectura del formato de archivos de clip studio (.clip) (https://github.com/aodaruma/clipfile-rs)

-Roxane Wolf:Diseñadora del ícono de la aplicación "Nyx" (comisión por encargo). https://t.me/RoxaneDraws

-Theo Jade:Tester

-Equipo de Krita:El codigo fuente de Krita fue usado como referencia para el soporte del formato archivos de krita (.kra) (https://invent.kde.org/graphics/krita)

## Licencia

NaixStudioPaint esta licenciado bajo PolyForm Noncommercial
License 1.0.0.

Copyright (c) 2026 Nyper Yuhgard

Revisar [LICENSE](LICENSE) para mayor informacion (Solo en ingles).

Los avisos de terceros y componentes incluidos se encuentran en
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md). La aclaración sobre assets
gráficos está en [ASSET_LICENSE](ASSET_LICENSE).

