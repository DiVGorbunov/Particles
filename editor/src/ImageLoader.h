#pragma once

#include <particles/core/Image.h>

#include <QString>

#include <memory>

// Decodes an image file (PNG, JPEG, ... whatever Qt's image plugins read) into an engine
// Image. `path` may be a Qt resource path (":/..."). Returns nullptr and logs on failure.
std::shared_ptr<particles::Image> LoadImage(const QString& path);
