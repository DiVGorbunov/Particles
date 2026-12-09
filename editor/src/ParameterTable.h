#pragma once

#include <particles/simulation/Parameters.h>

#include <QString>
#include <QTableWidget>

#include <functional>

// Two-column table (parameter, editor widget) built from the parameters an object reports
// through particles::ParameterVisitor: sliders with spin boxes for floats, spin boxes, check
// boxes, combo boxes, color buttons, key lists for curves and gradients, a file picker for
// textures. Widgets write straight into the reported values and then emit ParameterChanged.
class ParameterTable final : public QTableWidget
{
    Q_OBJECT

public:
    using ReflectFunction = std::function<void(particles::ParameterVisitor&)>;

    explicit ParameterTable(QWidget* parent = nullptr);

    // Replaces the rows with the parameters `reflect` reports. The values must outlive the
    // rows: call Clear (or Show again) before the object that owns them goes away.
    void Show(const ReflectFunction& reflect);
    void Clear();

signals:
    void ParameterChanged();
    // Something to tell the user, e.g. that a picked file could not be loaded.
    void MessageReported(const QString& message);

private:
    friend class ParameterRowBuilder;
};
