#include "ImageLoader.h"

#include <QBuffer>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QImageReader>
#include <QtDebug>

#include <cstring>
#include <span>
#include <string_view>

namespace {

std::shared_ptr<particles::Image> ToEngineImage(const QImage& source, const QString& name)
{
    // RGBA8888 is byte order R, G, B, A in memory: the engine's RGBA8 layout.
    const QImage rgba = source.convertToFormat(QImage::Format_RGBA8888);

    auto image = std::make_shared<particles::Image>();
    image->name = name.toStdString();
    image->width = static_cast<uint32_t>(rgba.width());
    image->height = static_cast<uint32_t>(rgba.height());
    image->pixels.resize(static_cast<size_t>(image->width) * image->height * 4);

    // QImage rows may be padded; copy them one by one into tightly packed rows.
    const size_t rowBytes = static_cast<size_t>(image->width) * 4;
    for (uint32_t y = 0; y < image->height; ++y)
    {
        std::memcpy(image->pixels.data() + y * rowBytes, rgba.constScanLine(static_cast<int>(y)), rowBytes);
    }
    return image;
}

} // namespace

std::shared_ptr<particles::Image> LoadImage(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
    {
        qWarning().noquote() << "Cannot open image" << path << ":" << file.errorString();
        return nullptr;
    }
    return LoadImageFromData(file.readAll(), path);
}

std::shared_ptr<particles::Image> LoadImageFromData(const QByteArray& data, const QString& name)
{
    QBuffer buffer;
    buffer.setData(data);
    QImageReader reader(&buffer);
    const QImage source = reader.read();
    if (source.isNull())
    {
        qWarning().noquote() << "Cannot decode image" << name << ":" << reader.errorString();
        return nullptr;
    }
    std::shared_ptr<particles::Image> image = ToEngineImage(source, QFileInfo(name).fileName());
    // Kept so the image can be saved with the asset as the original file.
    image->sourceFile.assign(data.begin(), data.end());
    return image;
}

particles::ImageDecoder GetImageDecoder()
{
    return [](std::string_view name, std::span<const uint8_t> data) {
        const QByteArray bytes(reinterpret_cast<const char*>(data.data()), static_cast<qsizetype>(data.size()));
        return LoadImageFromData(bytes, QString::fromUtf8(name.data(), static_cast<qsizetype>(name.size())));
    };
}
