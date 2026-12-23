// Draws docs/logo.svg in every size an app icon needs. Run this only when the logo changes:
//   make-app-icons docs/logo.svg packaging
#include <QBuffer>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QPainter>
#include <QSvgRenderer>
#include <QtEndian>

using namespace Qt::StringLiterals;

namespace
{
QByteArray picture(QSvgRenderer& logo, int size, qreal share)
{
    QImage image(size, size, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    QPainter painter(&image);
    const qreal side = size * share;
    logo.render(&painter, QRectF((size - side) / 2, (size - side) / 2, side, side));
    painter.end();
    QByteArray png;
    QBuffer buffer(&png);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "PNG");
    return png;
}

template <typename Number> void add(QByteArray& data, Number number, bool bigEndian = false)
{
    const Number ordered = bigEndian ? qToBigEndian(number) : qToLittleEndian(number);
    data.append(reinterpret_cast<const char*>(&ordered), sizeof ordered);
}

QByteArray windowsIcon(QSvgRenderer& logo)
{
    const QList<int> sizes{16, 20, 24, 32, 40, 48, 64, 256};
    QByteArray list;
    QByteArray pictures;
    add<quint16>(list, 0);
    add<quint16>(list, 1);
    add<quint16>(list, quint16(sizes.size()));
    const quint32 start = quint32(6 + 16 * sizes.size());
    for (const int size : sizes) {
        const QByteArray png = picture(logo, size, 1);
        // One byte each for the width and height, where 0 stands for 256.
        add<quint8>(list, quint8(size));
        add<quint8>(list, quint8(size));
        add<quint16>(list, 0);
        add<quint16>(list, 1);
        add<quint16>(list, 32);
        add<quint32>(list, quint32(png.size()));
        add<quint32>(list, start + quint32(pictures.size()));
        pictures += png;
    }
    return list + pictures;
}

QByteArray macIcon(QSvgRenderer& logo)
{
    // Mac icons leave a margin: the shape is 824 of 1024 points wide.
    constexpr qreal share = 824.0 / 1024.0;
    const QList<std::pair<QByteArray, int>> kinds{{"icp4", 16},  {"ic11", 32},  {"icp5", 32},
                                                  {"ic12", 64},  {"ic07", 128}, {"ic13", 256},
                                                  {"ic08", 256}, {"ic14", 512}, {"ic09", 512},
                                                  {"ic10", 1024}};
    QByteArray pictures;
    for (const auto& [kind, size] : kinds) {
        const QByteArray png = picture(logo, size, share);
        pictures += kind;
        add<quint32>(pictures, quint32(png.size() + 8), true);
        pictures += png;
    }
    QByteArray file = "icns";
    add<quint32>(file, quint32(pictures.size() + 8), true);
    return file + pictures;
}

bool save(const QString& name, const QByteArray& data)
{
    QDir().mkpath(QFileInfo(name).path());
    QFile file(name);
    return file.open(QIODevice::WriteOnly) && file.write(data) == data.size();
}
} // namespace

int main(int argc, char* argv[])
{
    QCoreApplication app(argc, argv);
    const QStringList arguments = QCoreApplication::arguments();
    if (arguments.size() != 3) {
        qCritical("make-app-icons <logo.svg> <packaging folder>");
        return 1;
    }
    QSvgRenderer logo(arguments[1]);
    if (!logo.isValid()) {
        qCritical("Could not read %ls", qUtf16Printable(arguments[1]));
        return 1;
    }
    const bool isSaved = save(arguments[2] + "/windows/slantcut.ico"_L1, windowsIcon(logo)) &&
                         save(arguments[2] + "/macos/Slantcut.icns"_L1, macIcon(logo));
    if (!isSaved)
        qCritical("Could not write the icons");
    return isSaved ? 0 : 1;
}
