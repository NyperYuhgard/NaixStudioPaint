#pragma once

#include <QByteArray>
#include <QString>
#include <QStringList>
#include <QVector>

#include <functional>

namespace nsp {

/// El valor de una columna tal y como lo deja SQLite en su registro.
struct SqlValue
{
    enum Tipo { Nulo, Entero, Real, Texto, Blob };

    Tipo tipo = Nulo;
    qint64 entero = 0;
    double real = 0;
    QByteArray datos;   // TEXTO y BLOB comparten hueco

    bool esNulo() const { return tipo == Nulo; }

    /// CLIP STUDIO mete reales y enteros en la misma columna según la versión
    /// (`CanvasWidth` vale 1080.0 en unos archivos y 1080 en otros), así que la
    /// lectura tolerante vive aquí en vez de duplicada en cada sitio de uso.
    qint64 comoEntero() const;
    double comoReal() const;
    QString comoTexto() const;
    QByteArray comoBytes() const;
};

/// Lector de SQLite de solo lectura, escrito a mano para el importador de
/// `.clip`.
///
/// La base va empotrada dentro del contenedor y SIN alinear a página, así que
/// no se puede pasar por ningún sitio que espere un fichero: se le enseña el
/// buffer y el byte donde empieza. Nada se vuelve a volcar a disco.
///
/// Solo entiende lo que hace falta para sacar filas de una tabla: la cabecera,
/// el B-tree de tabla (nodo interior `0x05` y hoja `0x0d`), el registro con su
/// cabecera serial y las páginas de desbordamiento. Los índices, el modo WAL,
/// `WITHOUT ROWID`, el UTF-16, las páginas con espacio reservado y la lista
/// libre se rechazan con error claro; sobre lo que no se conoce no se improvisa.
///
/// Todas las longitudes que salen del fichero se comprueban antes de usarlas, y
/// el recorrido del árbol lleva anti-ciclo y tope de páginas: un `.clip`
/// mutilado tiene que dar error, no lectura fuera de rango.
class SqliteFile
{
public:
    /// `imagen` es el buffer donde vive la base; no se posee, así que quien
    /// llama tiene que mantenerla viva mientras dure el lector. `offsetDb` es
    /// el byte en el que empieza.
    bool open(const uchar *imagen, qint64 bytes, qint64 offsetDb, QString *error);

    /// Nombres de columna, en el orden de la tabla, y página raíz de su B-tree.
    /// Los ordinales se leen del `CREATE TABLE` que guarda `sqlite_master`:
    /// CLIP STUDIO añade columnas con cada versión y darlos por fijados se
    /// rompería con el primer archivo nuevo.
    bool columnas(const QString &tabla, QStringList *nombres, qint64 *raiz,
                  QString *error) const;

    /// Recorre las filas de la tabla echadas por `raiz`. El visitante devuelve
    /// false para parar el recorrido. Devuelve false solo cuando el archivo está
    /// mal, no cuando el visitante paró antes de acabar.
    bool escanear(qint64 raiz, int nCols,
                  const std::function<bool (const QVector<SqlValue> &)> &visita,
                  QString *error = nullptr) const;

    int tamanoPagina() const { return m_tamanoPagina; }
    qint64 paginas() const { return m_paginas; }

    /// El principio de la página `numero` (la primera es la 1). Expuesto para
    /// el arnés, que comprueba el lector contra un volcado de verdad.
    const uchar *pagina(qint64 numero) const;

private:
    int util() const { return m_tamanoPagina; }
    int maxLocal() const;
    int minLocal() const;

    /// El payload de una celda de hoja, juntando la parte local con las páginas
    /// de desbordamiento si la hay.
    bool payload(qint64 paginaNumero, const uchar *p, int disponibles, qint64 total,
                 QByteArray *out, QString *error) const;

    /// Las filas de una página hoja, una a una, al visitante. `desfase` vale 100
    /// en la página 1, que lleva delante la cabecera de la base.
    bool hoja(const uchar *p, int desfase,
              const std::function<bool (const QVector<SqlValue> &)> &visita,
              int nCols, qint64 numero, bool *interrumpio, QString *error) const;

    const uchar *m_imagen = nullptr;
    qint64 m_bytes = 0;
    qint64 m_offsetDb = 0;
    int m_tamanoPagina = 0;
    qint64 m_paginas = 0;
    bool m_abierta = false;
};

} // namespace nsp
