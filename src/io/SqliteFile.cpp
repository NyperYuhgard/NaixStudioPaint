#include "io/SqliteFile.h"

#include <QChar>
#include <QSet>

#include <cmath>
#include <cstring>

namespace nsp {

namespace {

/// Los topes del lector. Una base de datos de un `.clip` real tiene del orden de
/// trescientas páginas y tablas de sesenta columnas, así que esto solo corta
/// archivos mutilados, nunca de verdad.
constexpr qint64 kMaxPaginas = 1LL << 20;
constexpr int kMaxColumnas = 2048;
constexpr qint64 kMaxBytesFila = 8LL * 1024 * 1024;

qint64 be16(const uchar *d)
{
    return qint64((qint64(d[0]) << 8) | d[1]);
}

qint64 be32(const uchar *d)
{
    return qint64(qint64(d[0]) << 24 | qint64(d[1]) << 16 | qint64(d[2]) << 8 | d[3]);
}

quint64 be64u(const uchar *d)
{
    quint64 v = 0;
    for (int i = 0; i < 8; ++i)
        v = (v << 8) | d[i];
    return v;
}

/// El varint de SQLite: 1 a 9 bytes, el bit alto dice que sigue. Con nueve bytes
/// entra el entero de 64 bits entero, y ahí el primer byte aporta de 1 a 7 bits
/// en vez de 7 justos, que es lo que hace el bucle de abajo al desplazar siete.
bool varint(const uchar *d, int disponibles, qint64 *valor, int *consumidos)
{
    quint64 v = 0;
    int i = 0;
    for (; i < 8; ++i) {
        if (i >= disponibles)
            return false;
        const uchar b = d[i];
        v = (i == 0) ? quint64(b & 0x7f) : (v << 7) | quint64(b & 0x7f);
        if (!(b & 0x80)) {
            *consumidos = i + 1;
            *valor = qint64(v);
            return true;
        }
    }
    if (disponibles < 9)
        return false;
    v = (v << 8) | quint64(d[8]);
    *consumidos = 9;
    *valor = qint64(v);
    return true;
}

double beDouble(const uchar *d)
{
    const quint64 bits = be64u(d);
    double salida;
    std::memcpy(&salida, &bits, sizeof(salida));
    return salida;
}

/// Los colores de la clave de una columna del `CREATE TABLE`, para no partirla
/// por una coma que está dentro de un texto o de un paréntesis.
enum class Cortando { Normal, Comilla, Doble, Corchete };

/// El identificador que abre un trozo de `CREATE TABLE`, o vacío si el trozo es
/// una restricción de tabla y no una columna.
QString nombreDeColumna(const QString &trozo)
{
    QString t = trozo.trimmed();
    if (t.isEmpty())
        return QString();
    static const QStringList restricciones = {
        QStringLiteral("PRIMARY"), QStringLiteral("UNIQUE"), QStringLiteral("CHECK"),
        QStringLiteral("CONSTRAINT"), QStringLiteral("FOREIGN")
    };
    for (const QString &clave : restricciones) {
        if (t.startsWith(clave, Qt::CaseInsensitive)) {
            const QChar despues = t.size() > clave.size() ? t.at(clave.size()) : QLatin1Char(' ');
            if (despues.isSpace() || despues == QLatin1Char('('))
                return QString();
        }
    }
    QChar apertura = QLatin1Char('\0');
    QChar cierre = QLatin1Char('\0');
    if (t.startsWith(QLatin1Char('"'))) {
        apertura = cierre = QLatin1Char('"');
    } else if (t.startsWith(QLatin1Char('`'))) {
        apertura = cierre = QLatin1Char('`');
    } else if (t.startsWith(QLatin1Char('['))) {
        apertura = QLatin1Char('[');
        cierre = QLatin1Char(']');
    }
    if (apertura != QLatin1Char('\0')) {
        const int fin = t.indexOf(cierre, 1);
        return fin > 0 ? t.mid(1, fin - 1) : QString();
    }
    int fin = 0;
    while (fin < t.size() && !t.at(fin).isSpace() && t.at(fin) != QLatin1Char('(')
           && t.at(fin) != QLatin1Char(','))
        ++fin;
    return t.left(fin);
}

/// Las columnas, en orden, sacadas del texto del `CREATE TABLE`.
bool nombresDesdeCreate(const QString &sql, QStringList *nombres, QString *error)
{
    const int abre = sql.indexOf(QLatin1Char('('));
    if (abre < 0) {
        if (error)
            *error = QStringLiteral("el CREATE TABLE no lleva paréntesis de columnas");
        return false;
    }
    Cortando estado = Cortando::Normal;
    int profundidad = 0;
    QString trozo;
    for (int i = abre + 1; i < sql.size(); ++i) {
        const QChar c = sql.at(i);
        if (estado == Cortando::Normal) {
            if (c == QLatin1Char('\''))
                estado = Cortando::Comilla;
            else if (c == QLatin1Char('"'))
                estado = Cortando::Doble;
            else if (c == QLatin1Char('['))
                estado = Cortando::Corchete;
            else if (c == QLatin1Char('('))
                ++profundidad;
            else if (c == QLatin1Char(')')) {
                if (profundidad == 0) {
                    const QString nombre = nombreDeColumna(trozo);
                    if (!nombre.isEmpty())
                        nombres->append(nombre);
                    return !nombres->isEmpty();
                }
                --profundidad;
            } else if (c == QLatin1Char(',') && profundidad == 0) {
                const QString nombre = nombreDeColumna(trozo);
                if (!nombre.isEmpty())
                    nombres->append(nombre);
                trozo.clear();
                continue;
            }
        } else {
            // Dentro de un texto entre comillas las comas y los paréntesis no
            // cortan nada; aquí solo se vigila el cierre.
            if ((estado == Cortando::Comilla && c == QLatin1Char('\''))
                || (estado == Cortando::Doble && c == QLatin1Char('"'))
                || (estado == Cortando::Corchete && c == QLatin1Char(']')))
                estado = Cortando::Normal;
        }
        trozo += c;
    }
    if (error)
        *error = QStringLiteral("el CREATE TABLE se acaba sin cerrar el paréntesis");
    return false;
}

/// El tipo serial de SQLite convertido a (qué es, cuántos bytes ocupa en el
/// cuerpo del registro). Devuelve falso para los reservados y desconocidos.
bool desdeSerial(qint64 t, SqlValue::Tipo *tipo, int *largo)
{
    *largo = 0;
    if (t == 0) {
        *tipo = SqlValue::Nulo;
        return true;
    }
    if (t >= 1 && t <= 4) {
        *tipo = SqlValue::Entero;
        *largo = int(t);
        return true;
    }
    if (t == 5) {   // entero de 48 bits
        *tipo = SqlValue::Entero;
        *largo = 6;
        return true;
    }
    if (t == 6) {
        *tipo = SqlValue::Entero;
        *largo = 8;
        return true;
    }
    if (t == 7) {
        *tipo = SqlValue::Real;
        *largo = 8;
        return true;
    }
    if (t == 8 || t == 9) {
        // El 0 y el 1 enteros, escritos sin cuerpo. El 12 y el 13 NO son estos
        // atajos: son el texto y el blob de longitud cero, que es como SQLite
        // los usa de verdad.
        *tipo = SqlValue::Entero;
        return true;
    }
    if (t == 10 || t == 11 || t < 0)
        return false;
    if (t % 2 == 0) {
        *tipo = SqlValue::Texto;
        *largo = int((t - 12) / 2);
    } else {
        *tipo = SqlValue::Blob;
        *largo = int((t - 13) / 2);
    }
    return *largo >= 0;
}

/// Partir el registro ya junto (cabecera serial + cuerpo) en sus valores.
bool registro(const QByteArray &cuerpo, int nCols, QVector<SqlValue> *fila, QString *error)
{
    const uchar *d = reinterpret_cast<const uchar *>(cuerpo.constData());
    const int n = cuerpo.size();
    qint64 largoCab = 0;
    int usados = 0;
    if (!varint(d, n, &largoCab, &usados) || largoCab < usados || largoCab > n) {
        if (error)
            *error = QStringLiteral("la cabecera serial del registro se sale de su hueco");
        return false;
    }
    QVector<qint64> seriales;
    int pos = usados;
    while (pos < int(largoCab)) {
        qint64 t = 0;
        int u = 0;
        if (!varint(d + pos, int(largoCab) - pos, &t, &u)) {
            if (error)
                *error = QStringLiteral("un tipo serial se acaba antes de la cabecera");
            return false;
        }
        pos += u;
        seriales.append(t);
        if (seriales.size() > nCols)
            break;
    }
    if (seriales.size() > nCols) {
        if (error)
            *error = QStringLiteral("el registro trae más columnas que la tabla");
        return false;
    }

    fila->resize(nCols);
    int cuerpoDesde = int(largoCab);
    for (int i = 0; i < seriales.size(); ++i) {
        SqlValue valor;
        int largo = 0;
        if (!desdeSerial(seriales[i], &valor.tipo, &largo)) {
            if (error)
                *error = QStringLiteral("tipo serial %1 reservado o desconocido").arg(seriales[i]);
            return false;
        }
        if (seriales[i] == 9)
            valor.entero = 1;
        if (cuerpoDesde + largo > n) {
            if (error)
                *error = QStringLiteral("el cuerpo del registro se corta en la columna %1").arg(i);
            return false;
        }
        const uchar *q = d + cuerpoDesde;
        switch (valor.tipo) {
        case SqlValue::Entero:
            if (largo > 0) {
                quint64 v = 0;
                for (int b = 0; b < largo; ++b)
                    v = (v << 8) | qint64(q[b]);
                // Signo por el bit alto: SQLite guarda enteros con signo, y los
                // ocho bytes ya ocupan el entero entero, así que ahí no hay que
                // extender nada.
                if (largo < 8 && (qint64(q[0]) & 0x80))
                    v |= ~((1ULL << (8 * largo)) - 1);
                valor.entero = qint64(v);
            }
            break;
        case SqlValue::Real:
            valor.real = beDouble(q);
            break;
        case SqlValue::Texto:
        case SqlValue::Blob:
            valor.datos = QByteArray(int(largo), Qt::Uninitialized);
            std::memcpy(valor.datos.data(), q, size_t(largo));
            break;
        case SqlValue::Nulo:
            break;
        }
        cuerpoDesde += largo;
        (*fila)[i] = valor;
    }
    // SQLite permite filas escritas antes de un `ALTER TABLE ADD COLUMN`: les
    // faltan las últimas columnas y valen NULL.
    for (int i = seriales.size(); i < nCols; ++i)
        (*fila)[i] = SqlValue();
    return true;
}

} // namespace

qint64 SqlValue::comoEntero() const
{
    switch (tipo) {
    case Entero:
        return entero;
    case Real:
        return qint64(std::llround(real));
    case Texto:
    case Blob:
        return QString::fromUtf8(datos).toLongLong();
    case Nulo:
        break;
    }
    return 0;
}

double SqlValue::comoReal() const
{
    switch (tipo) {
    case Real:
        return real;
    case Entero:
        return double(entero);
    case Texto:
    case Blob:
        return QString::fromUtf8(datos).toDouble();
    case Nulo:
        break;
    }
    return 0.0;
}

QString SqlValue::comoTexto() const
{
    if (tipo == Texto || tipo == Blob)
        return QString::fromUtf8(datos);
    if (tipo == Entero)
        return QString::number(entero);
    if (tipo == Real)
        return QString::number(real);
    return QString();
}

QByteArray SqlValue::comoBytes() const
{
    return tipo == Nulo ? QByteArray() : datos;
}

bool SqliteFile::open(const uchar *imagen, qint64 bytes, qint64 offsetDb, QString *error)
{
    m_imagen = nullptr;
    m_bytes = 0;
    m_offsetDb = 0;
    m_tamanoPagina = 0;
    m_paginas = 0;
    m_abierta = false;

    auto fallar = [error](const QString &motivo) {
        if (error)
            *error = motivo;
        return false;
    };

    if (!imagen || offsetDb < 0 || bytes < offsetDb + 100)
        return fallar(QStringLiteral("no hay ni cabecera de SQLite donde tocaba"));
    if (std::memcmp(imagen + offsetDb, "SQLite format 3", 15) != 0 || imagen[offsetDb + 15] != 0)
        return fallar(QStringLiteral("la base empotrada no es SQLite"));

    int pagina = int(be16(imagen + offsetDb + 16));
    if (pagina == 1)
        pagina = 65536;   // así se escribe la página más grande: un bit, no 65536
    if (pagina < 512 || pagina > 65536 || (pagina & (pagina - 1)) != 0)
        return fallar(QStringLiteral("tamaño de página %1, no soportado").arg(pagina));
    if (imagen[offsetDb + 18] != 1 || imagen[offsetDb + 19] != 1)
        return fallar(QStringLiteral("la base está en modo WAL o escrita por una "
                                     "versión que no conozco"));
    if (imagen[offsetDb + 20] != 0)
        return fallar(QStringLiteral("las páginas llevan espacio reservado al final"));
    if (imagen[offsetDb + 21] != 64 || imagen[offsetDb + 22] != 32)
        return fallar(QStringLiteral("los factores de relleno no son los de siempre"));

    const qint64 texto = be32(imagen + offsetDb + 56);
    if (texto != 1)
        return fallar(QStringLiteral("el texto de la base no va en UTF-8"));

    const qint64 declaradas = be32(imagen + offsetDb + 28);
    if (declaradas <= 0)
        return fallar(QStringLiteral("la cabecera no dice cuántas páginas tiene la base"));
    if (declaradas > kMaxPaginas)
        return fallar(QStringLiteral("la cabecera promete %1 páginas").arg(declaradas));
    if (offsetDb + declaradas * qint64(pagina) > bytes)
        return fallar(QStringLiteral("la base promete %1 páginas y solo caben %2 bytes")
                          .arg(declaradas).arg(bytes - offsetDb));

    m_imagen = imagen;
    m_bytes = bytes;
    m_offsetDb = offsetDb;
    m_tamanoPagina = pagina;
    m_paginas = declaradas;
    m_abierta = true;
    return true;
}

int SqliteFile::maxLocal() const
{
    // En una hoja de TABLA el tope de payload que se queda en la página es
    // U-35, no la fórmula de (U-12)·64/255, que es para las hojas de ÍNDICE.
    // Confundirlas hace rechazar filas de tres kilos que están enteras en su
    // página, como el CREATE TABLE de `Project` en cualquier .clip.
    return qMax(0, util() - 35);
}

int SqliteFile::minLocal() const
{
    // El mínimo que tiene que quedarse en la hoja en cuanto algo se va a
    // desbordamiento: ((U-12)·32/255) − 23, unos 489 bytes con páginas de 4096.
    const int u = util();
    return qMax(0, int(qint64(u - 12) * 32 / 255) - 23);
}

const uchar *SqliteFile::pagina(qint64 numero) const
{
    return m_imagen + m_offsetDb + (numero - 1) * qint64(m_tamanoPagina);
}

bool SqliteFile::payload(qint64 paginaNumero, const uchar *p, int disponibles, qint64 total,
                         QByteArray *out, QString *error) const
{
    const int X = maxLocal();
    const int M = minLocal();
    const int salto = util() - 4;

    // Cuántos bytes del registro se quedan en la hoja. Si caben todos, todos; y
    // si no, la cuenta del formato: M + (P−M) mod (U−4), que es justo la que
    // deja la última página de desbordamiento llena. Sale mayor que X en
    // registros que apenas pasan del tope, y entonces el formato manda quedarse
    // en el mínimo M.
    qint64 local = total;
    if (total > X) {
        const qint64 k = qint64(M) + (total - M) % salto;
        local = qMin<qint64>(k > X ? M : k, total);
    }

    if (local >= total) {
        if (disponibles < total) {
            if (error)
                *error = QStringLiteral("el registro de la página %1 no cabe en su hueco")
                             .arg(paginaNumero);
            return false;
        }
        *out = QByteArray(reinterpret_cast<const char *>(p), int(total));
        return true;
    }
    if (total > kMaxBytesFila) {
        if (error)
            *error = QStringLiteral("una fila pide %1 bytes, demasiado").arg(total);
        return false;
    }

    // Recorrer la cadena valida por sí solo: tiene que dar exactamente `total`
    // bytes y acabar en página que no declare sucesor. Se prueba el reparto del
    // formato y, si un archivo raro escribió otro, los dos bordes del rango
    // admittingo; con eso no hace falta barrer los casi cuatro mil valores
    // posibles ni aceptar un desbordamiento que no cuadre.
    auto intentarlo = [&](qint64 q, QByteArray *destino) -> bool {
        if (q < M || q > X + 1 || disponibles < q + 4)
            return false;
        const qint64 primera = be32(p + q);
        if (primera < 1 || primera > m_paginas)
            return false;
        QByteArray junto(reinterpret_cast<const char *>(p), int(q));
        qint64 actual = primera;
        for (int dada = 0; ; ++dada) {
            if (dada > kMaxPaginas || actual < 1 || actual > m_paginas)
                return false;
            const uchar *o = pagina(actual);
            const int faltan = int(qMin<qint64>(salto, total - junto.size()));
            junto.append(reinterpret_cast<const char *>(o + 4), faltan);
            if (junto.size() == total) {
                if (be32(o) != 0)
                    return false;
                if (destino)
                    *destino = junto;
                return true;
            }
            actual = be32(o);
        }
    };

    const QVector<qint64> candidatos = {local, X, M};
    for (qint64 q : candidatos) {
        if (intentarlo(q, out))
            return true;
    }
    if (error)
        *error = QStringLiteral("la cadena de desbordamiento de la página %1 no "
                                "cuadra con su tamaño declarado").arg(paginaNumero);
    return false;
}

bool SqliteFile::hoja(const uchar *p, int desfase,
                      const std::function<bool (const QVector<SqlValue> &)> &visita,
                      int nCols, qint64 numero, bool *interrumpio, QString *error) const
{
    *interrumpio = false;
    const int celdas = int(be16(p + desfase + 3));
    if (celdas < 0 || celdas * 2 > util() - (desfase + 8)) {
        if (error)
            *error = QStringLiteral("la página %1 declara %2 filas y no caben")
                         .arg(numero).arg(celdas);
        return false;
    }
    for (int i = 0; i < celdas; ++i) {
        const int principio = int(be16(p + desfase + 8 + i * 2));
        if (principio < desfase + 8 + celdas * 2 || principio >= util()) {
            if (error)
                *error = QStringLiteral("el puntero de la fila %1 de la página %2 no "
                                        "cae dentro de la página").arg(i).arg(numero);
            return false;
        }
        const uchar *celda = p + principio;
        const int hueco = util() - principio;
        qint64 total = 0;
        int usados = 0;
        if (!varint(celda, hueco, &total, &usados) || total <= 0) {
            if (error)
                *error = QStringLiteral("la fila %1 de la página %2 no declara su tamaño")
                             .arg(i).arg(numero);
            return false;
        }
        qint64 identificador = 0;
        int rowId = 0;
        if (!varint(celda + usados, hueco - usados, &identificador, &rowId)) {
            if (error)
                *error = QStringLiteral("la fila %1 de la página %2 no trae rowid")
                             .arg(i).arg(numero);
            return false;
        }
        const int desde = usados + rowId;
        QByteArray cuerpo;
        if (!payload(numero, celda + desde, hueco - desde, total, &cuerpo, error))
            return false;
        QVector<SqlValue> fila;
        if (!registro(cuerpo, nCols, &fila, error))
            return false;
        if (!visita(fila)) {
            *interrumpio = true;
            return true;
        }
    }
    return true;
}

bool SqliteFile::escanear(qint64 raiz, int nCols,
                          const std::function<bool (const QVector<SqlValue> &)> &visita,
                          QString *error) const
{
    auto fallar = [error](const QString &motivo) {
        if (error)
            *error = motivo;
        return false;
    };
    if (!m_abierta)
        return fallar(QStringLiteral("la base no está abierta"));
    if (nCols <= 0 || nCols > kMaxColumnas)
        return fallar(QStringLiteral("la tabla pide %1 columnas").arg(nCols));
    if (raiz < 1 || raiz > m_paginas)
        return fallar(QStringLiteral("la raíz de la tabla está fuera de la base"));

    // El árbol se recorre con una pila propia y no con recursión: un archivo
    // mutilado puede tener el B-tree tan hondo que la pila del programa reviente
    // antes que el lector.
    QVector<qint64> pila;
    QSet<qint64> vistas;
    pila.push_back(raiz);
    while (!pila.isEmpty()) {
        const qint64 numero = pila.takeLast();
        if (vistas.contains(numero))
            return fallar(QStringLiteral("el árbol repite la página %1: hay un ciclo")
                              .arg(numero));
        vistas.insert(numero);
        if (vistas.size() > kMaxPaginas)
            return fallar(QStringLiteral("el árbol tiene más páginas de las admisibles"));

        // La página 1 lleva delante los cien bytes de la cabecera de la base.
        const int desfase = numero == 1 ? 100 : 0;
        const uchar *p = pagina(numero);
        const uchar tipo = p[desfase];
        if (tipo != 0x0d && tipo != 0x05)
            return fallar(tipo == 0x0a || tipo == 0x02
                              ? QStringLiteral("la página %1 es de un índice, y los índices "
                                               "no se leen aquí").arg(numero)
                              : QStringLiteral("tipo de página %1 inesperado").arg(int(tipo)));
        const int celdas = int(be16(p + desfase + 3));
        if (celdas < 0 || celdas * 2 > util() - (desfase + 8))
            return fallar(QStringLiteral("la página %1 declara %2 celdas y no caben")
                              .arg(numero).arg(celdas));

        if (tipo == 0x0d) {
            bool interrumpio = false;
            if (!hoja(p, desfase, visita, nCols, numero, &interrumpio, error))
                return false;
            if (interrumpio)
                return true;
            continue;
        }

        // Nodo interior: cada celda apunta al hijo de la izquierda y la cabecera
        // guarda el de más a la derecha. Se empujan al revés para sacarlos en
        // orden de rowid.
        const qint64 derecha = be32(p + desfase + 8);
        QVector<qint64> hijos;
        hijos.reserve(celdas + 1);
        // En un nodo interior los punteros de celda empiezan cuatro bytes más
        // tarde que en una hoja, porque delante tienen al hijo de más a la
        // derecha.
        for (int i = 0; i < celdas; ++i) {
            const int principio = int(be16(p + desfase + 12 + i * 2));
            if (principio < desfase + 12 + celdas * 2 || principio > util() - 5)
                return fallar(QStringLiteral("el puntero de la celda %1 de la página %2 no "
                                             "cae dentro de la página").arg(i).arg(numero));
            hijos.append(be32(p + principio));
        }
        hijos.append(derecha);
        for (int i = hijos.size() - 1; i >= 0; --i) {
            if (hijos[i] < 1 || hijos[i] > m_paginas)
                return fallar(QStringLiteral("la página %1 apunta a un hijo fuera de la "
                                             "base").arg(numero));
            pila.push_back(hijos[i]);
        }
    }
    return true;
}

bool SqliteFile::columnas(const QString &tabla, QStringList *nombres, qint64 *raiz,
                          QString *error) const
{
    nombres->clear();
    *raiz = 0;
    if (!m_abierta) {
        if (error)
            *error = QStringLiteral("la base no está abierta");
        return false;
    }

    // `sqlite_master` es la única tabla cuya raíz se puede dar por fija: la
    // página 1, con cinco columnas — type, name, table_name, rootpage y sql.
    bool encontrada = false;
    QString problema;
    const bool ok = escanear(1, 5, [&](const QVector<SqlValue> &fila) {
        if (fila.size() < 5)
            return true;
        if (fila[0].comoTexto() != QLatin1String("table") || fila[1].comoTexto() != tabla)
            return true;
        encontrada = true;
        *raiz = fila[3].comoEntero();
        const QString sql = fila[4].comoTexto();
        if (sql.contains(QStringLiteral("WITHOUT ROWID"), Qt::CaseInsensitive))
            problema = QStringLiteral("la tabla %1 es WITHOUT ROWID y ese otro árbol no lo "
                                      "leo").arg(tabla);
        else if (!nombresDesdeCreate(sql, nombres, &problema))
            problema = QStringLiteral("no se le sacan las columnas al CREATE TABLE de "
                                      "%1").arg(tabla);
        return false;
    }, error);
    if (!ok)
        return false;
    if (!encontrada) {
        if (error)
            *error = QStringLiteral("la tabla %1 no está en la base").arg(tabla);
        return false;
    }
    if (!problema.isEmpty()) {
        nombres->clear();
        *raiz = 0;
        if (error)
            *error = problema;
        return false;
    }
    return true;
}

} // namespace nsp
