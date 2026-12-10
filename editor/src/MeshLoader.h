#pragma once

#include <particles/core/Fbx.h>
#include <particles/core/Mesh.h>

#include <QByteArray>
#include <QString>

#include <memory>

// Reads FBX models into engine Meshes (LoadFbxMesh); their embedded textures are decoded with Qt
// (ImageLoader). Warnings go to the console.

// `path` may be a Qt resource path (":/..."). Returns nullptr and logs on failure.
std::shared_ptr<particles::Mesh> LoadMesh(const QString& path);

// File contents, e.g. from a file the user picked; `name` is used for logs and UI and names the
// mesh after the file.
particles::MeshLoadResult LoadMeshFromData(const QByteArray& data, const QString& name);
