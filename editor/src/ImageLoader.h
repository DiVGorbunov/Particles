#pragma once

#include <particles/core/Image.h>

#include <QByteArray>
#include <QString>

#include <memory>

// Decodes images (PNG, JPEG, ... whatever Qt's image plugins read) into engine Images.
// Both return nullptr and log on failure.

// `path` may be a Qt resource path (":/...").
std::shared_ptr<particles::Image> LoadImage(const QString& path);

// Encoded file contents, e.g. from a file the user picked; `name` is used for logs and UI.
std::shared_ptr<particles::Image> LoadImageFromData(const QByteArray& data, const QString& name);

// LoadImageFromData for the engine's loaders, which ask the host to decode the image files they
// find embedded (particle system XML, FBX models).
particles::ImageDecoder GetImageDecoder();
