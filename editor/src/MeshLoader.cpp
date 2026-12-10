#include "MeshLoader.h"

#include "ImageLoader.h"

#include <QFile>
#include <QFileInfo>
#include <QtDebug>

#include <span>

std::shared_ptr<particles::Mesh> LoadMesh(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
    {
        qWarning().noquote() << "Cannot open model" << path << ":" << file.errorString();
        return nullptr;
    }
    particles::MeshLoadResult result = LoadMeshFromData(file.readAll(), path);
    if (!result.mesh)
    {
        qWarning().noquote() << "Cannot read model" << path << ":" << QString::fromStdString(result.error);
    }
    return std::move(result.mesh);
}

particles::MeshLoadResult LoadMeshFromData(const QByteArray& data, const QString& name)
{
    const std::span<const uint8_t> bytes(reinterpret_cast<const uint8_t*>(data.constData()),
                                         static_cast<size_t>(data.size()));
    particles::MeshLoadResult result =
        particles::LoadFbxMesh(bytes, QFileInfo(name).fileName().toStdString(), GetImageDecoder());
    for (const std::string& warning : result.warnings)
    {
        qWarning().noquote() << "Model" << name << ":" << QString::fromStdString(warning);
    }
    return result;
}
