#include "ParameterTable.h"

#include "ImageLoader.h"
#include "MeshLoader.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMenu>
#include <QPointer>
#include <QPushButton>
#include <QSlider>
#include <QSpinBox>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <vector>

using namespace particles;

namespace {

using Changed = std::function<void()>;

constexpr int kSliderSteps = 1000;
constexpr const char* kImageFilter = "Images (*.png *.jpg *.jpeg *.bmp *.gif *.webp)";
constexpr const char* kModelFilter = "FBX models (*.fbx)";
constexpr const char* kVectorFieldFilter = "Vector fields (*.fga)";

QString ToQString(std::string_view text)
{
    return QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size()));
}

int DecimalsFor(float step)
{
    return step >= 1.0f ? 0 : std::clamp(static_cast<int>(std::ceil(-std::log10(step) - 1e-4f)), 1, 6);
}

QWidget* MakeRow(QWidget* parent, QHBoxLayout*& layout)
{
    auto* row = new QWidget(parent);
    layout = new QHBoxLayout(row);
    layout->setContentsMargins(2, 1, 2, 1);
    layout->setSpacing(4);
    return row;
}

// Numbers are shown and typed with a decimal point whatever the system locale says.
QLocale NumberLocale()
{
    QLocale locale = QLocale::c();
    locale.setNumberOptions(QLocale::OmitGroupSeparator);
    return locale;
}

QDoubleSpinBox* MakeSpinBox(QWidget* parent, float value, const FloatHint& hint, const QString& prefix = {})
{
    auto* spin = new QDoubleSpinBox(parent);
    spin->setLocale(NumberLocale());
    spin->setRange(hint.min, hint.max);
    spin->setSingleStep(hint.step);
    spin->setDecimals(DecimalsFor(hint.step));
    spin->setPrefix(prefix);
    spin->setValue(value);
    spin->setMinimumWidth(64);
    return spin;
}

// Slider and spin box editing the same float; the spin box is the one that writes the value.
QWidget* MakeFloatEditor(QWidget* parent, float& value, const FloatHint& hint, Changed changed)
{
    QHBoxLayout* layout = nullptr;
    QWidget* row = MakeRow(parent, layout);

    auto* slider = new QSlider(Qt::Horizontal, row);
    slider->setRange(0, kSliderSteps);
    QDoubleSpinBox* spin = MakeSpinBox(row, value, hint);

    const float span = std::max(hint.max - hint.min, 1e-6f);
    const auto toSlider = [hint, span](double v) {
        return static_cast<int>(std::lround((v - hint.min) / span * kSliderSteps));
    };
    slider->setValue(toSlider(value));

    QObject::connect(spin, &QDoubleSpinBox::valueChanged, row, [&value, slider, toSlider, changed](double v) {
        value = static_cast<float>(v);
        const QSignalBlocker blocker(slider);
        slider->setValue(toSlider(v));
        changed();
    });
    QObject::connect(slider, &QSlider::valueChanged, row, [spin, hint, span](int position) {
        spin->setValue(hint.min + span * static_cast<float>(position) / kSliderSteps);
    });

    layout->addWidget(slider, 1);
    layout->addWidget(spin);
    return row;
}

// Several spin boxes in a row, each writing one float.
QWidget* MakeSpinBoxRow(QWidget* parent, std::initializer_list<std::pair<QString, float*>> fields, const FloatHint& hint,
                        Changed changed)
{
    QHBoxLayout* layout = nullptr;
    QWidget* row = MakeRow(parent, layout);
    for (const auto& [prefix, field] : fields)
    {
        QDoubleSpinBox* spin = MakeSpinBox(row, *field, hint, prefix);
        QObject::connect(spin, &QDoubleSpinBox::valueChanged, row, [field, changed](double v) {
            *field = static_cast<float>(v);
            changed();
        });
        layout->addWidget(spin, 1);
    }
    return row;
}

QColor ToQColor(const Color& color)
{
    return QColor::fromRgbF(std::clamp(color.r, 0.0f, 1.0f), std::clamp(color.g, 0.0f, 1.0f),
                            std::clamp(color.b, 0.0f, 1.0f), std::clamp(color.a, 0.0f, 1.0f));
}

void PaintSwatch(QPushButton* button, const Color& color)
{
    const QColor qcolor = ToQColor(color);
    button->setText(qcolor.name(QColor::HexArgb));
    // Readable text on light and dark swatches.
    const QString text = qcolor.lightnessF() > 0.55f ? QStringLiteral("black") : QStringLiteral("white");
    button->setStyleSheet(QStringLiteral("background-color: %1; color: %2;").arg(qcolor.name(), text));
}

// Button showing a color; a click opens a small popup with R, G, B, A sliders that edit the
// color live (clicking outside closes it). Unlike QColorDialog it fits the editor panel,
// which on the web is also the whole Qt screen.
QPushButton* MakeColorButton(QWidget* parent, Color& value, Changed changed)
{
    auto* button = new QPushButton(parent);
    PaintSwatch(button, value);
    QObject::connect(button, &QPushButton::clicked, button, [button, &value, changed] {
        // A child of the window, not of the button: it must not inherit the swatch style sheet.
        auto* popup = new QFrame(button->window(), Qt::Popup);
        popup->setAttribute(Qt::WA_DeleteOnClose);
        popup->setFrameShape(QFrame::StyledPanel);
        auto* layout = new QGridLayout(popup);
        layout->setContentsMargins(8, 8, 8, 8);
        layout->setHorizontalSpacing(6);

        float* channels[] = { &value.r, &value.g, &value.b, &value.a };
        const QString names[] = { QStringLiteral("R"), QStringLiteral("G"), QStringLiteral("B"), QStringLiteral("A") };
        for (int i = 0; i < 4; ++i)
        {
            auto* slider = new QSlider(Qt::Horizontal, popup);
            slider->setRange(0, 255);
            slider->setMinimumWidth(160);
            auto* spin = new QSpinBox(popup);
            spin->setRange(0, 255);
            const int initial = static_cast<int>(std::lround(std::clamp(*channels[i], 0.0f, 1.0f) * 255.0f));
            slider->setValue(initial);
            spin->setValue(initial);

            QObject::connect(slider, &QSlider::valueChanged, spin, &QSpinBox::setValue);
            QObject::connect(spin, &QSpinBox::valueChanged, slider, &QSlider::setValue);
            // Context `button`: nothing is written once the row (and the value) is gone.
            QObject::connect(spin, &QSpinBox::valueChanged, button, [button, &value, channel = channels[i], changed](int v) {
                *channel = static_cast<float>(v) / 255.0f;
                PaintSwatch(button, value);
                changed();
            });

            layout->addWidget(new QLabel(names[i], popup), i, 0);
            layout->addWidget(slider, i, 1);
            layout->addWidget(spin, i, 2);
        }

        // Below the button, kept inside the window.
        popup->adjustSize();
        const QRect area = button->window()->geometry();
        QPoint position = button->mapToGlobal(QPoint(0, button->height()));
        position.setX(std::clamp(position.x(), area.left(), std::max(area.left(), area.right() - popup->width())));
        if (position.y() + popup->height() > area.bottom())
        {
            position.setY(button->mapToGlobal(QPoint(0, 0)).y() - popup->height());
        }
        popup->move(position);
        popup->show();
    });
    return button;
}

// Editable list of curve keys: one row per key (time, value, remove) and an "Add key" button.
// Edits go to a copy of the keys, which is written back to the curve as a whole.
template <typename T>
class KeyListEditor final : public QWidget
{
public:
    using ValueEditorFactory = std::function<QWidget*(QWidget* parent, T& value, Changed changed)>;

    KeyListEditor(QWidget* parent, particles::Curve<T>& curve, ValueEditorFactory makeValueEditor, Changed changed,
                  Changed resized)
        : QWidget(parent)
        , m_curve(curve)
        , m_keys(curve.GetKeys().begin(), curve.GetKeys().end())
        , m_makeValueEditor(std::move(makeValueEditor))
        , m_changed(std::move(changed))
        , m_resized(std::move(resized))
    {
        m_layout = new QVBoxLayout(this);
        m_layout->setContentsMargins(0, 0, 0, 0);
        m_layout->setSpacing(1);
        Rebuild();
    }

private:
    using Key = typename particles::Curve<T>::Key;

    void Commit()
    {
        m_curve.SetKeys(m_keys);
        m_changed();
    }

    void Rebuild()
    {
        while (QLayoutItem* item = m_layout->takeAt(0))
        {
            delete item->widget();
            delete item;
        }

        for (size_t i = 0; i < m_keys.size(); ++i)
        {
            QHBoxLayout* layout = nullptr;
            QWidget* row = MakeRow(this, layout);

            QDoubleSpinBox* time = MakeSpinBox(row, m_keys[i].time, { 0.0f, 1.0f, 0.01f }, QStringLiteral("t "));
            QObject::connect(time, &QDoubleSpinBox::valueChanged, row, [this, i](double v) {
                m_keys[i].time = static_cast<float>(v);
                Commit();
            });

            auto* remove = new QPushButton(QStringLiteral("x"), row);
            remove->setToolTip(tr("Remove key"));
            remove->setFixedWidth(24);
            remove->setEnabled(m_keys.size() > 1);
            QObject::connect(remove, &QPushButton::clicked, row, [this, i] {
                // Rebuilding deletes this button: do it once the click has been handled.
                QMetaObject::invokeMethod(this, [this, i] {
                    m_keys.erase(m_keys.begin() + static_cast<std::ptrdiff_t>(i));
                    Commit();
                    Rebuild();
                }, Qt::QueuedConnection);
            });

            layout->addWidget(time);
            layout->addWidget(m_makeValueEditor(row, m_keys[i].value, [this] { Commit(); }), 1);
            layout->addWidget(remove);
            m_layout->addWidget(row);
        }

        auto* add = new QPushButton(tr("Add key"), this);
        QObject::connect(add, &QPushButton::clicked, this, [this] {
            QMetaObject::invokeMethod(this, [this] {
                // A new key at the end, or halfway between the last two.
                Key key = m_keys.empty() ? Key{} : m_keys.back();
                if (m_keys.size() >= 2)
                {
                    const Key& previous = m_keys[m_keys.size() - 2];
                    key.time = (previous.time + m_keys.back().time) * 0.5f;
                    key.value = m_curve.Evaluate(key.time);
                }
                m_keys.push_back(key);
                std::ranges::sort(m_keys, {}, &Key::time);
                Commit();
                Rebuild();
            }, Qt::QueuedConnection);
        });
        m_layout->addWidget(add);
        // Widgets added to a visible parent are shown on the next event loop pass, and hidden
        // ones do not count in the size hint: resize the table row after that.
        QMetaObject::invokeMethod(this, [this] { m_resized(); }, Qt::QueuedConnection);
    }

    particles::Curve<T>& m_curve;
    std::vector<Key> m_keys;
    ValueEditorFactory m_makeValueEditor;
    Changed m_changed;
    Changed m_resized;
    QVBoxLayout* m_layout = nullptr;
};

} // namespace

// Adds one table row per reported parameter.
class ParameterRowBuilder final : public ParameterVisitor
{
public:
    explicit ParameterRowBuilder(ParameterTable& table)
        : m_table(table)
    {
    }

    void Float(const ParameterName& name, float& value, const FloatHint& hint) override
    {
        AddRow(name, MakeFloatEditor(&m_table, value, hint, Notify()));
    }

    void Range(const ParameterName& name, FloatRange& value, const FloatHint& hint) override
    {
        AddRow(name, MakeSpinBoxRow(&m_table, { { QStringLiteral("min "), &value.min }, { QStringLiteral("max "), &value.max } },
                                    hint, Notify()));
    }

    void Vector(const ParameterName& name, Float3& value, const FloatHint& hint) override
    {
        AddRow(name, MakeSpinBoxRow(&m_table,
                                    { { QStringLiteral("x "), &value.x }, { QStringLiteral("y "), &value.y },
                                      { QStringLiteral("z "), &value.z } },
                                    hint, Notify()));
    }

    void UInt(const ParameterName& name, uint32_t& value, uint32_t min, uint32_t max) override
    {
        auto* spin = new QSpinBox(&m_table);
        spin->setLocale(NumberLocale());
        spin->setRange(static_cast<int>(min), static_cast<int>(std::min<uint32_t>(max, INT32_MAX)));
        spin->setValue(static_cast<int>(value));
        spin->setKeyboardTracking(false); // e.g. capacity changes restart the system: not per keystroke
        QObject::connect(spin, &QSpinBox::valueChanged, spin, [&value, changed = Notify()](int v) {
            value = static_cast<uint32_t>(v);
            changed();
        });
        AddRow(name, spin);
    }

    void Bool(const ParameterName& name, bool& value) override
    {
        auto* check = new QCheckBox(&m_table);
        check->setChecked(value);
        QObject::connect(check, &QCheckBox::toggled, check, [&value, changed = Notify()](bool checked) {
            value = checked;
            changed();
        });
        AddRow(name, check);
    }

    void Text(const ParameterName& name, std::string& value) override
    {
        auto* edit = new QLineEdit(QString::fromStdString(value), &m_table);
        QObject::connect(edit, &QLineEdit::editingFinished, edit, [edit, &value, changed = Notify()] {
            const std::string text = edit->text().trimmed().toStdString();
            if (!text.empty() && text != value)
            {
                value = text;
                changed();
            }
        });
        AddRow(name, edit);
    }

    void ColorValue(const ParameterName& name, Color& value) override
    {
        AddRow(name, MakeColorButton(&m_table, value, Notify()));
    }

    void Curve(const ParameterName& name, FloatCurve& value, const FloatHint& valueHint) override
    {
        const auto makeValueEditor = [valueHint](QWidget* parent, float& keyValue, Changed changed) -> QWidget* {
            QDoubleSpinBox* spin = MakeSpinBox(parent, keyValue, valueHint, QStringLiteral("value "));
            QObject::connect(spin, &QDoubleSpinBox::valueChanged, spin, [&keyValue, changed](double v) {
                keyValue = static_cast<float>(v);
                changed();
            });
            return spin;
        };
        AddRow(name, new KeyListEditor<float>(&m_table, value, makeValueEditor, Notify(), ResizeRows()));
    }

    void Gradient(const ParameterName& name, ColorGradient& value) override
    {
        const auto makeValueEditor = [](QWidget* parent, Color& keyValue, Changed changed) -> QWidget* {
            return MakeColorButton(parent, keyValue, std::move(changed));
        };
        AddRow(name, new KeyListEditor<Color>(&m_table, value, makeValueEditor, Notify(), ResizeRows()));
    }

    void Texture(const ParameterName& name, std::shared_ptr<const Image>& value) override
    {
        QHBoxLayout* layout = nullptr;
        QWidget* row = MakeRow(&m_table, layout);

        auto* label = new QLabel(row);
        const auto describe = [](const std::shared_ptr<const Image>& image) {
            return image ? QStringLiteral("%1 (%2x%3)")
                               .arg(QString::fromStdString(image->name))
                               .arg(image->width)
                               .arg(image->height)
                         : QObject::tr("none (default)");
        };
        label->setText(describe(value));
        label->setToolTip(label->text());

        auto* browse = new QPushButton(QObject::tr("Browse..."), row);
        auto* clear = new QPushButton(QStringLiteral("x"), row);
        clear->setToolTip(QObject::tr("Use no texture"));
        clear->setFixedWidth(24);

        ParameterTable* table = &m_table;
        const auto assign = [label, &value, describe, changed = Notify()](std::shared_ptr<const Image> image) {
            value = std::move(image);
            label->setText(describe(value));
            label->setToolTip(label->text());
            changed();
        };

        // The browser (web) or the system (desktop) file picker; the contents arrive later.
        QObject::connect(browse, &QPushButton::clicked, row, [table, guard = QPointer<QWidget>(row), assign] {
            QFileDialog::getOpenFileContent(QString::fromLatin1(kImageFilter),
                                            [table, guard, assign](const QString& fileName, const QByteArray& content) {
                if (fileName.isEmpty())
                {
                    return; // cancelled
                }
                if (guard.isNull())
                {
                    // The selection changed while the picker was open; the row is gone.
                    emit table->MessageReported(
                        QObject::tr("Texture '%1' ignored: its component is no longer shown").arg(fileName));
                    return;
                }
                std::shared_ptr<Image> image = LoadImageFromData(content, fileName);
                if (!image)
                {
                    emit table->MessageReported(QObject::tr("Cannot read '%1' as an image").arg(fileName));
                    return;
                }
                emit table->MessageReported(QObject::tr("Loaded texture '%1' (%2x%3)")
                                                .arg(fileName)
                                                .arg(image->width)
                                                .arg(image->height));
                assign(std::move(image));
            });
        });
        QObject::connect(clear, &QPushButton::clicked, row, [assign] { assign(nullptr); });

        layout->addWidget(label, 1);
        layout->addWidget(browse);
        layout->addWidget(clear);
        AddRow(name, row);
    }

    void MeshValue(const ParameterName& name, std::shared_ptr<const Mesh>& value) override
    {
        QHBoxLayout* layout = nullptr;
        QWidget* row = MakeRow(&m_table, layout);

        auto* label = new QLabel(row);
        const auto describe = [](const std::shared_ptr<const Mesh>& mesh) {
            return mesh ? QObject::tr("%1 (%n triangle(s))", nullptr, static_cast<int>(mesh->GetTriangleCount()))
                              .arg(QString::fromStdString(mesh->name))
                        : QObject::tr("none (cube)");
        };
        label->setText(describe(value));
        label->setToolTip(label->text());

        auto* browse = new QPushButton(QObject::tr("Browse..."), row);
        auto* clear = new QPushButton(QStringLiteral("x"), row);
        clear->setToolTip(QObject::tr("Use no mesh"));
        clear->setFixedWidth(24);

        ParameterTable* table = &m_table;
        const auto assign = [label, &value, describe, changed = Notify()](std::shared_ptr<const Mesh> mesh) {
            value = std::move(mesh);
            label->setText(describe(value));
            label->setToolTip(label->text());
            changed();
        };

        // The browser (web) or the system (desktop) file picker; the contents arrive later.
        QObject::connect(browse, &QPushButton::clicked, row, [table, guard = QPointer<QWidget>(row), assign] {
            QFileDialog::getOpenFileContent(QString::fromLatin1(kModelFilter),
                                            [table, guard, assign](const QString& fileName, const QByteArray& content) {
                if (fileName.isEmpty())
                {
                    return; // cancelled
                }
                if (guard.isNull())
                {
                    // The selection changed while the picker was open; the row is gone.
                    emit table->MessageReported(
                        QObject::tr("Model '%1' ignored: its component is no longer shown").arg(fileName));
                    return;
                }
                MeshLoadResult result = LoadMeshFromData(content, fileName);
                if (!result.mesh)
                {
                    emit table->MessageReported(QObject::tr("Cannot read '%1' as an FBX model: %2")
                                                    .arg(fileName, QString::fromStdString(result.error)));
                    return;
                }
                QString message = QObject::tr("Loaded model '%1' (%n triangle(s)", nullptr,
                                              static_cast<int>(result.mesh->GetTriangleCount()))
                                      .arg(fileName);
                message += result.mesh->albedo ? QObject::tr(", with its texture)") : QObject::tr(", no texture)");
                if (!result.warnings.empty())
                {
                    message += QStringLiteral(": ") + QString::fromStdString(result.warnings.front());
                }
                emit table->MessageReported(message);
                assign(std::move(result.mesh));
            });
        });
        QObject::connect(clear, &QPushButton::clicked, row, [assign] { assign(nullptr); });

        layout->addWidget(label, 1);
        layout->addWidget(browse);
        layout->addWidget(clear);
        AddRow(name, row);
    }

    void VectorFieldValue(const ParameterName& name, std::shared_ptr<const VectorField>& value) override
    {
        QHBoxLayout* layout = nullptr;
        QWidget* row = MakeRow(&m_table, layout);

        auto* label = new QLabel(row);
        const auto describe = [](const std::shared_ptr<const VectorField>& field) {
            return field ? QStringLiteral("%1 (%2x%3x%4)")
                               .arg(QString::fromStdString(field->name))
                               .arg(field->sizeX)
                               .arg(field->sizeY)
                               .arg(field->sizeZ)
                         : QObject::tr("none");
        };
        label->setText(describe(value));
        label->setToolTip(label->text());

        // One button, so the row fits the narrow panel: generated fields and FGA files.
        auto* change = new QPushButton(QObject::tr("Change"), row);
        auto* clear = new QPushButton(QStringLiteral("x"), row);
        clear->setToolTip(QObject::tr("Use no field"));
        clear->setFixedWidth(24);

        ParameterTable* table = &m_table;
        const auto assign = [label, &value, describe, changed = Notify()](std::shared_ptr<const VectorField> field) {
            value = std::move(field);
            label->setText(describe(value));
            label->setToolTip(label->text());
            changed();
        };

        // Each pattern again gives the next seed, so repeated picks show other variations.
        auto* menu = new QMenu(change);
        for (const VectorFieldPattern pattern : { VectorFieldPattern::CurlNoise, VectorFieldPattern::Vortex })
        {
            QAction* action = menu->addAction(QObject::tr("Generate: %1").arg(ToQString(GetVectorFieldPatternLabel(pattern))));
            QObject::connect(action, &QAction::triggered, row, [table, &value, assign, pattern] {
                VectorFieldGenerator generator;
                generator.pattern = pattern;
                if (value && value->generator && value->generator->pattern == pattern)
                {
                    generator = *value->generator;
                    ++generator.seed;
                }
                std::shared_ptr<VectorField> field = GenerateVectorField(generator);
                emit table->MessageReported(QObject::tr("Generated vector field '%1' (seed %2)")
                                                .arg(QString::fromStdString(field->name))
                                                .arg(generator.seed));
                assign(std::move(field));
            });
        }
        menu->addSeparator();
        QAction* import = menu->addAction(QObject::tr("Import FGA file..."));
        change->setMenu(menu);

        // The browser (web) or the system (desktop) file picker; the contents arrive later.
        QObject::connect(import, &QAction::triggered, row, [table, guard = QPointer<QWidget>(row), assign] {
            QFileDialog::getOpenFileContent(QString::fromLatin1(kVectorFieldFilter),
                                            [table, guard, assign](const QString& fileName, const QByteArray& content) {
                if (fileName.isEmpty())
                {
                    return; // cancelled
                }
                if (guard.isNull())
                {
                    emit table->MessageReported(
                        QObject::tr("Vector field '%1' ignored: its module is no longer shown").arg(fileName));
                    return;
                }
                const auto* bytes = reinterpret_cast<const uint8_t*>(content.constData());
                VectorFieldLoadResult result = LoadFga({ bytes, static_cast<size_t>(content.size()) },
                                                       QFileInfo(fileName).completeBaseName().toStdString());
                if (!result.field)
                {
                    emit table->MessageReported(QObject::tr("Cannot read '%1' as an FGA vector field: %2")
                                                    .arg(fileName, QString::fromStdString(result.error)));
                    return;
                }
                emit table->MessageReported(QObject::tr("Loaded vector field '%1' (%2x%3x%4)")
                                                .arg(fileName)
                                                .arg(result.field->sizeX)
                                                .arg(result.field->sizeY)
                                                .arg(result.field->sizeZ));
                assign(std::move(result.field));
            });
        });
        QObject::connect(clear, &QPushButton::clicked, row, [assign] { assign(nullptr); });

        layout->addWidget(label, 1);
        layout->addWidget(change);
        layout->addWidget(clear);
        AddRow(name, row);
    }

    void Choice(const ParameterName& name, std::span<const ChoiceOption> options, std::function<int()> get,
                std::function<void(int)> set) override
    {
        auto* combo = new QComboBox(&m_table);
        for (const ChoiceOption& option : options)
        {
            combo->addItem(ToQString(option.label));
        }
        combo->setCurrentIndex(get());
        QObject::connect(combo, &QComboBox::currentIndexChanged, combo, [set, changed = Notify()](int index) {
            if (index >= 0)
            {
                set(index);
                changed();
            }
        });
        AddRow(name, combo);
    }

private:
    Changed Notify() const
    {
        ParameterTable* table = &m_table;
        return [table] { emit table->ParameterChanged(); };
    }

    Changed ResizeRows() const
    {
        ParameterTable* table = &m_table;
        return [table] { table->resizeRowsToContents(); };
    }

    void AddRow(const ParameterName& name, QWidget* editor)
    {
        const int row = m_table.rowCount();
        m_table.insertRow(row);
        auto* label = new QTableWidgetItem(ToQString(name.label));
        label->setFlags(Qt::ItemIsEnabled);
        label->setToolTip(label->text());
        m_table.setItem(row, 0, label);
        m_table.setCellWidget(row, 1, editor);
    }

    ParameterTable& m_table;
};

ParameterTable::ParameterTable(QWidget* parent)
    : QTableWidget(0, 2, parent)
{
    setHorizontalHeaderLabels({ tr("Parameter"), tr("Value") });
    horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    verticalHeader()->hide();
    setSelectionMode(QAbstractItemView::NoSelection);
    setFocusPolicy(Qt::NoFocus);
    setWordWrap(false);
}

void ParameterTable::Show(const ReflectFunction& reflect)
{
    Clear();
    ParameterRowBuilder builder(*this);
    reflect(builder);
    resizeRowsToContents();
}

void ParameterTable::Clear()
{
    // Removing the rows deletes their widgets, which hold references to the values.
    setRowCount(0);
}
