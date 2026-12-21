#include "ParticleSystemEditor.h"

#include "ImageLoader.h"
#include "ParameterTable.h"
#include "SceneFile.h"
#include "ViewportGizmo.h"

#include <particles/scene/CameraComponent.h>
#include <particles/scene/Scene.h>
#include <particles/scene/ParticleSystemComponent.h>
#include <particles/scene/Scene.h>
#include <particles/scene/SceneObject.h>
#include <particles/simulation/Modules.h>
#include <particles/simulation/ParticleSystemXml.h>

#include <QFileDialog>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMenu>
#include <QPointer>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSplitter>
#include <QTimer>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <QtDebug>

#include <algorithm>
#include <iterator>
#include <span>
#include <vector>

using namespace particles;

namespace {

constexpr int kNodeRole = Qt::UserRole;

QString ToQString(std::string_view text)
{
    return QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size()));
}

QString StageName(ModuleStage stage)
{
    switch (stage)
    {
    case ModuleStage::Spawn:      return QObject::tr("Spawn");
    case ModuleStage::Initialize: return QObject::tr("Initialize");
    case ModuleStage::Update:     return QObject::tr("Update");
    }
    return {};
}

template <typename Module>
void AddModuleItems(std::vector<std::unique_ptr<Module>>& stack, std::vector<EmitterModule*>& out)
{
    for (const auto& module : stack)
    {
        out.push_back(module.get());
    }
}

std::vector<EmitterModule*> GetStageModules(EmitterAsset& emitter, ModuleStage stage)
{
    std::vector<EmitterModule*> modules;
    switch (stage)
    {
    case ModuleStage::Spawn:      AddModuleItems(emitter.spawnModules, modules); break;
    case ModuleStage::Initialize: AddModuleItems(emitter.initializeModules, modules); break;
    case ModuleStage::Update:     AddModuleItems(emitter.updateModules, modules); break;
    }
    return modules;
}

// A unique "Emitter N" name within the asset.
std::string MakeEmitterName(const ParticleSystemAsset& asset)
{
    for (int index = static_cast<int>(asset.emitters.size()) + 1;; ++index)
    {
        std::string name = "Emitter " + std::to_string(index);
        const bool taken = std::ranges::any_of(asset.emitters, [&name](const auto& e) { return e->name == name; });
        if (!taken)
        {
            return name;
        }
    }
}

// The renderer types as options of a choice parameter, in registry order.
std::span<const ChoiceOption> GetRendererTypeOptions()
{
    static const std::vector<ChoiceOption> options = [] {
        std::vector<ChoiceOption> result;
        for (const RendererType& type : GetRendererTypes())
        {
            result.push_back({ type.id, type.name });
        }
        return result;
    }();
    return options;
}

int GetRendererTypeIndex(const RendererDesc& renderer)
{
    const std::span<const RendererType> types = GetRendererTypes();
    const auto it = std::ranges::find(types, renderer.GetTypeId(), &RendererType::id);
    return it != types.end() ? static_cast<int>(it - types.begin()) : 0;
}

QString RendererItemText(const RendererDesc& renderer)
{
    return QObject::tr("Renderer: %1").arg(ToQString(renderer.GetTypeName()));
}

// A new emitter that is visible right away: a soft white puff rising from a small sphere.
void FillDefaultEmitter(EmitterAsset& emitter)
{
    emitter.maxParticles = 500;
    emitter.simulationSpace = SimulationSpace::World;
    emitter.renderer->blendMode = BlendMode::Additive;

    emitter.AddModule<SpawnRateModule>().rate = 40.0f;
    auto& sphere = emitter.AddModule<SphereShapeModule>();
    sphere.radius = 0.1f;
    sphere.speed = { 0.3f, 0.7f };
    emitter.AddModule<InitLifetimeModule>().lifetime = { 1.5f, 2.5f };
    emitter.AddModule<InitSizeModule>().size = { 0.08f, 0.12f };
    emitter.AddModule<ColorOverLifeModule>().gradient = {
        { 0.0f, { 1.0f, 1.0f, 1.0f, 1.0f } },
        { 1.0f, { 1.0f, 1.0f, 1.0f, 0.0f } },
    };
}

} // namespace

ParticleSystemEditor::ParticleSystemEditor(Scene& scene, ViewportGizmo& gizmo, std::vector<EditableParticleSystem> systems,
                                           QWidget* parent)
    : QWidget(parent)
    , m_scene(scene)
    , m_gizmo(gizmo)
    , m_systems(std::make_move_iterator(systems.begin()), std::make_move_iterator(systems.end()))
{
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(4);

    // Buttons.
    auto* buttons = new QHBoxLayout();
    buttons->setSpacing(4);
    m_addEmitterButton = new QPushButton(tr("+ Emitter"), this);
    m_addEmitterButton->setToolTip(tr("Add an emitter to the selected particle system"));
    m_addModuleButton = new QPushButton(tr("+ Module"), this);
    m_addModuleButton->setToolTip(tr("Add a module (component) to the selected emitter"));
    m_removeButton = new QPushButton(tr("Remove"), this);
    m_removeButton->setToolTip(tr("Remove the selected particle system (from the scene), emitter or module"));
    m_restartButton = new QPushButton(tr("Restart"), this);
    m_restartButton->setToolTip(tr("Restart the selected particle system"));
    for (QPushButton* button : { m_addEmitterButton, m_addModuleButton, m_removeButton, m_restartButton })
    {
        buttons->addWidget(button);
    }
    connect(m_addEmitterButton, &QPushButton::clicked, this, &ParticleSystemEditor::AddEmitter);
    connect(m_addModuleButton, &QPushButton::clicked, this, &ParticleSystemEditor::ShowAddModuleMenu);
    connect(m_removeButton, &QPushButton::clicked, this, &ParticleSystemEditor::RemoveSelected);
    connect(m_restartButton, &QPushButton::clicked, this, &ParticleSystemEditor::RestartSelected);

    // The whole scene.
    auto* sceneButtons = new QHBoxLayout();
    sceneButtons->setSpacing(4);
    m_openSceneButton = new QPushButton(tr("Open scene..."), this);
    m_openSceneButton->setToolTip(tr("Replace every particle system with those of a scene file"));
    m_saveSceneButton = new QPushButton(tr("Save scene..."), this);
    m_saveSceneButton->setToolTip(tr("Save every particle system, where it stands, as a scene file"));
    sceneButtons->addWidget(m_openSceneButton);
    sceneButtons->addWidget(m_saveSceneButton);
    connect(m_openSceneButton, &QPushButton::clicked, this, &ParticleSystemEditor::OpenSceneFromFile);
    connect(m_saveSceneButton, &QPushButton::clicked, this, &ParticleSystemEditor::SaveSceneToFile);

    // Files.
    auto* fileButtons = new QHBoxLayout();
    fileButtons->setSpacing(4);
    m_addSystemButton = new QPushButton(tr("+ System"), this);
    m_addSystemButton->setToolTip(tr("Add a new particle system with one emitter to the scene"));
    fileButtons->addWidget(m_addSystemButton);
    connect(m_addSystemButton, &QPushButton::clicked, this, &ParticleSystemEditor::AddNewSystem);
    m_importButton = new QPushButton(tr("Import..."), this);
    m_importButton->setToolTip(tr("Add a particle system from an XML file to the scene"));
    m_exportButton = new QPushButton(tr("Export..."), this);
    m_exportButton->setToolTip(tr("Save the selected particle system as an XML file"));
    fileButtons->addWidget(m_importButton);
    fileButtons->addWidget(m_exportButton);
    connect(m_importButton, &QPushButton::clicked, this, &ParticleSystemEditor::ImportSystem);
    connect(m_exportButton, &QPushButton::clicked, this, &ParticleSystemEditor::ExportSelected);

    // Tree above, properties below.
    auto* splitter = new QSplitter(Qt::Vertical, this);
    splitter->setChildrenCollapsible(false);

    m_tree = new QTreeWidget(splitter);
    m_tree->setHeaderHidden(true);
    m_tree->setColumnCount(1);
    m_tree->setSelectionMode(QAbstractItemView::SingleSelection);
    connect(m_tree, &QTreeWidget::currentItemChanged, this, &ParticleSystemEditor::OnSelectionChanged);
    connect(m_tree, &QTreeWidget::itemChanged, this, &ParticleSystemEditor::OnItemChanged);

    auto* properties = new QWidget(splitter);
    auto* propertiesLayout = new QVBoxLayout(properties);
    propertiesLayout->setContentsMargins(0, 0, 0, 0);
    propertiesLayout->setSpacing(2);
    m_propertiesTitle = new QLabel(properties);
    m_propertiesTitle->setWordWrap(true);
    QFont titleFont = m_propertiesTitle->font();
    titleFont.setBold(true);
    m_propertiesTitle->setFont(titleFont);
    m_table = new ParameterTable(properties);
    propertiesLayout->addWidget(m_propertiesTitle);
    propertiesLayout->addWidget(m_table, 1);
    connect(m_table, &ParameterTable::ParameterChanged, this, &ParticleSystemEditor::OnParameterChanged);

    m_tableRefresh = new QTimer(this);
    m_tableRefresh->setSingleShot(true);
    m_tableRefresh->setInterval(120);
    connect(m_tableRefresh, &QTimer::timeout, this, [this] { ShowProperties(m_shown); });
    connect(m_table, &ParameterTable::MessageReported, this, &ParticleSystemEditor::Report);

    splitter->addWidget(m_tree);
    splitter->addWidget(properties);
    splitter->setStretchFactor(0, 2);
    splitter->setStretchFactor(1, 3);

    layout->addLayout(sceneButtons);
    layout->addLayout(fileButtons);
    layout->addLayout(buttons);
    layout->addWidget(splitter, 1);

    RebuildTree();
}

ParticleSystemEditor::~ParticleSystemEditor()
{
    // The table's widgets and the gizmo's target hold references into the systems: drop them first.
    m_gizmo.ClearTarget();
    m_table->Clear();
}

// ---------------------------------------------------------------------------------------------
// Tree
// ---------------------------------------------------------------------------------------------

QTreeWidgetItem* ParticleSystemEditor::AddItem(QTreeWidgetItem* parent, const QString& text, const Node& node)
{
    auto* item = parent ? new QTreeWidgetItem(parent) : new QTreeWidgetItem(m_tree);
    item->setText(0, text);
    item->setData(0, kNodeRole, static_cast<int>(m_nodes.size()));
    m_nodes.push_back(node);
    return item;
}

void ParticleSystemEditor::RebuildTree(const Node* select)
{
    const Node selection = select ? *select : Node{};
    QTreeWidgetItem* selectedItem = nullptr;
    const auto remember = [&](QTreeWidgetItem* item, const Node& node) {
        if (select && node.kind == selection.kind && node.system == selection.system &&
            node.emitter == selection.emitter && node.stage == selection.stage && node.module == selection.module)
        {
            selectedItem = item;
        }
    };

    {
        const QSignalBlocker blocker(m_tree);
        m_tree->clear();
        m_nodes.clear();

        if (m_scene.FindCamera() != nullptr)
        {
            const Node cameraNode{ NodeKind::Camera };
            QTreeWidgetItem* cameraItem = AddItem(nullptr, tr("Camera & post-processing"), cameraNode);
            cameraItem->setToolTip(0, tr("Exposure, bloom, tonemapping and distortion of the viewport"));
            remember(cameraItem, cameraNode);
        }
        {
            const Node lightingNode{ NodeKind::Lighting };
            QTreeWidgetItem* lightingItem = AddItem(nullptr, tr("Lighting & shadows"), lightingNode);
            lightingItem->setToolTip(0, tr("Sun, ambient light, shadows and particle lights of the scene"));
            remember(lightingItem, lightingNode);
        }

        for (EditableParticleSystem& system : m_systems)
        {
            const Node systemNode{ NodeKind::System, &system };
            QTreeWidgetItem* systemItem = AddItem(nullptr, ToQString(system.name), systemNode);
            QFont bold = systemItem->font(0);
            bold.setBold(true);
            systemItem->setFont(0, bold);
            remember(systemItem, systemNode);

            for (const auto& emitter : system.asset->emitters)
            {
                const Node emitterNode{ NodeKind::Emitter, &system, emitter.get() };
                QTreeWidgetItem* emitterItem = AddItem(systemItem, ToQString(emitter->name), emitterNode);
                remember(emitterItem, emitterNode);

                const Node rendererNode{ NodeKind::Renderer, &system, emitter.get() };
                remember(AddItem(emitterItem, RendererItemText(*emitter->renderer), rendererNode), rendererNode);

                for (const ModuleStage stage : { ModuleStage::Spawn, ModuleStage::Initialize, ModuleStage::Update })
                {
                    const Node stageNode{ NodeKind::Stage, &system, emitter.get(), stage };
                    QTreeWidgetItem* stageItem = AddItem(emitterItem, StageName(stage), stageNode);
                    QFont italic = stageItem->font(0);
                    italic.setItalic(true);
                    stageItem->setFont(0, italic);
                    remember(stageItem, stageNode);

                    for (EmitterModule* module : GetStageModules(*emitter, stage))
                    {
                        const Node moduleNode{ NodeKind::Module, &system, emitter.get(), stage, module };
                        QTreeWidgetItem* moduleItem = AddItem(stageItem, ToQString(module->GetTypeName()), moduleNode);
                        moduleItem->setFlags(moduleItem->flags() | Qt::ItemIsUserCheckable);
                        moduleItem->setCheckState(0, module->IsEnabled() ? Qt::Checked : Qt::Unchecked);
                        moduleItem->setToolTip(0, tr("Uncheck to disable the module"));
                        remember(moduleItem, moduleNode);
                    }
                }
            }
        }
        m_tree->expandAll();
        m_tree->setCurrentItem(selectedItem);
    }

    if (selectedItem)
    {
        m_tree->scrollToItem(selectedItem);
    }
    OnSelectionChanged();
}

const ParticleSystemEditor::Node* ParticleSystemEditor::GetSelectedNode() const
{
    const QTreeWidgetItem* item = m_tree->currentItem();
    if (!item)
    {
        return nullptr;
    }
    const int index = item->data(0, kNodeRole).toInt();
    return index >= 0 && index < static_cast<int>(m_nodes.size()) ? &m_nodes[static_cast<size_t>(index)] : nullptr;
}

void ParticleSystemEditor::OnItemChanged(QTreeWidgetItem* item)
{
    const int index = item->data(0, kNodeRole).toInt();
    if (index < 0 || index >= static_cast<int>(m_nodes.size()))
    {
        return;
    }
    const Node& node = m_nodes[static_cast<size_t>(index)];
    if (node.kind == NodeKind::Module)
    {
        const bool enabled = item->checkState(0) == Qt::Checked;
        if (enabled != node.module->IsEnabled())
        {
            node.module->SetEnabled(enabled);
            Report(tr("%1 %2").arg(ToQString(node.module->GetTypeName()), enabled ? tr("enabled") : tr("disabled")));
        }
    }
}

// ---------------------------------------------------------------------------------------------
// Properties
// ---------------------------------------------------------------------------------------------

void ParticleSystemEditor::OnSelectionChanged()
{
    const Node* node = GetSelectedNode();
    m_shown = node ? *node : Node{};
    UpdateButtons();
    UpdateGizmoTarget(node);

    if (!node)
    {
        m_table->Clear();
        m_propertiesTitle->setText(tr("Select a particle system, emitter or module"));
        return;
    }
    ShowProperties(*node);
}

void ParticleSystemEditor::UpdateGizmoTarget(const Node* node)
{
    if (node == nullptr || (node->kind != NodeKind::System && node->kind != NodeKind::Emitter))
    {
        m_gizmo.ClearTarget();
        return;
    }

    EditableParticleSystem* system = node->system;
    ViewportGizmo::Target target;
    if (node->kind == NodeKind::System)
    {
        // Systems are root objects: their position is their world position.
        target.getPosition = [system] { return system->object->GetWorldTransform().position; };
        target.setPosition = [system](const Float3& position) {
            system->position = position;
            ApplyPlacement(*system);
        };
    }
    else
    {
        // The emitter's offset is in the system's space (which may be turned).
        EmitterAsset* emitter = node->emitter;
        target.getPosition = [system, emitter] {
            return system->object->GetWorldTransform().TransformPoint(emitter->offset);
        };
        target.setPosition = [system, emitter](const Float3& position) {
            emitter->offset = system->object->GetWorldTransform().Inverse().TransformPoint(position);
        };
    }
    // The table shows the position too: keep it in step during the drag and exact after it.
    target.setPosition = [this, set = std::move(target.setPosition)](const Float3& position) {
        set(position);
        if (!m_tableRefresh->isActive())
        {
            m_tableRefresh->start();
        }
    };
    target.dragFinished = [this] {
        m_tableRefresh->stop();
        ShowProperties(m_shown);
    };
    m_gizmo.SetTarget(std::move(target));
}

void ParticleSystemEditor::ShowProperties(const Node& shown)
{
    const Node* node = &shown;
    if (node->system == nullptr && node->kind != NodeKind::Camera && node->kind != NodeKind::Lighting)
    {
        return; // nothing selected (a late table refresh after the selection went away)
    }
    switch (node->kind)
    {
    case NodeKind::System:
    {
        EditableParticleSystem* system = node->system;
        m_propertiesTitle->setText(tr("Particle system '%1'").arg(ToQString(system->name)));
        m_table->Show([system](ParameterVisitor& visitor) {
            visitor.Text({ "name", "Name" }, system->name);
            visitor.Vector({ "position", "Position" }, system->position, { -50.0f, 50.0f, 0.05f });
            visitor.Vector({ "rotation", "Rotation (degrees)" }, system->rotationDegrees, { -360.0f, 360.0f, 1.0f });
        });
        break;
    }
    case NodeKind::Emitter:
    {
        EmitterAsset* emitter = node->emitter;
        m_shownCapacity = emitter->maxParticles;
        m_shownSpace = static_cast<uint8_t>(emitter->simulationSpace);
        m_shownTarget = static_cast<uint8_t>(emitter->simulationTarget);
        m_propertiesTitle->setText(tr("Emitter '%1'").arg(ToQString(emitter->name)));
        m_table->Show([emitter](ParameterVisitor& visitor) { emitter->ReflectSettings(visitor); });
        break;
    }
    case NodeKind::Renderer:
    {
        EmitterAsset* emitter = node->emitter;
        EditableParticleSystem* system = node->system;
        m_propertiesTitle->setText(tr("Renderer of '%1'").arg(ToQString(emitter->name)));
        m_table->Show([this, system, emitter](ParameterVisitor& visitor) {
            // The type replaces the renderer and with it every row of this table, which must
            // not happen inside the combo box's own signal: change it from the event loop.
            const auto getType = [emitter] { return GetRendererTypeIndex(*emitter->renderer); };
            visitor.Choice({ "type", "Type" }, GetRendererTypeOptions(), getType, [this, system, emitter](int index) {
                QMetaObject::invokeMethod(
                    this, [this, system, emitter, index] { ChangeRendererType(system, emitter, index); },
                    Qt::QueuedConnection);
            });
            emitter->renderer->Reflect(visitor);
        });
        break;
    }
    case NodeKind::Stage:
        m_table->Clear();
        m_propertiesTitle->setText(
            tr("%1 stage of '%2': its modules run top to bottom. Add one with \"+ Module\".")
                .arg(StageName(node->stage), ToQString(node->emitter->name)));
        break;
    case NodeKind::Module:
    {
        EmitterModule* module = node->module;
        m_propertiesTitle->setText(
            tr("%1 (%2 module)").arg(ToQString(module->GetTypeName()), StageName(module->GetStage())));
        m_table->Show([module](ParameterVisitor& visitor) { module->Reflect(visitor); });
        break;
    }
    case NodeKind::Camera:
    {
        CameraComponent* camera = m_scene.FindCamera();
        if (camera == nullptr)
        {
            m_table->Clear();
            break;
        }
        m_propertiesTitle->setText(tr("Camera: the scene is rendered in HDR, then post-processed"));
        m_table->Show([camera](ParameterVisitor& visitor) {
            visitor.Float({ "fov", "Field of view (degrees)" }, camera->projection.verticalFovDegrees,
                          { 10.0f, 120.0f, 1.0f });
            camera->postProcess.Reflect(visitor);
        });
        break;
    }
    case NodeKind::Lighting:
    {
        m_propertiesTitle->setText(tr("Lighting: lit meshes and particles, shadows, particle lights"));
        LightingSettings& lighting = m_scene.lighting;
        m_table->Show([&lighting](ParameterVisitor& visitor) { lighting.Reflect(visitor); });
        break;
    }
    }
}

void ParticleSystemEditor::OnParameterChanged()
{
    QTreeWidgetItem* item = m_tree->currentItem();
    m_gizmo.Refresh(); // the position or offset may have changed in the table
    switch (m_shown.kind)
    {
    case NodeKind::System:
        ApplyPlacement(*m_shown.system);
        if (item)
        {
            item->setText(0, ToQString(m_shown.system->name));
        }
        m_propertiesTitle->setText(tr("Particle system '%1'").arg(ToQString(m_shown.system->name)));
        break;
    case NodeKind::Emitter:
    {
        EmitterAsset* emitter = m_shown.emitter;
        if (item)
        {
            item->setText(0, ToQString(emitter->name));
        }
        m_propertiesTitle->setText(tr("Emitter '%1'").arg(ToQString(emitter->name)));
        // Particle storage is sized, placed and put on the CPU or the GPU when the system starts.
        const uint8_t space = static_cast<uint8_t>(emitter->simulationSpace);
        const uint8_t target = static_cast<uint8_t>(emitter->simulationTarget);
        if (emitter->maxParticles != m_shownCapacity || space != m_shownSpace || target != m_shownTarget)
        {
            m_shownCapacity = emitter->maxParticles;
            m_shownSpace = space;
            m_shownTarget = target;
            Restart(*m_shown.system);
        }
        break;
    }
    default:
        break; // modules and the renderer are read every frame
    }
}

void ParticleSystemEditor::UpdateButtons()
{
    const Node* node = GetSelectedNode();
    const bool hasEmitter = node && node->emitter;
    m_addEmitterButton->setEnabled(node != nullptr || !m_systems.empty());
    m_addModuleButton->setEnabled(hasEmitter);
    m_removeButton->setEnabled(node && (node->kind == NodeKind::System || node->kind == NodeKind::Emitter ||
                                        node->kind == NodeKind::Module));
    const bool hasSystem = node && node->system;
    m_restartButton->setEnabled(hasSystem);
    m_exportButton->setEnabled(hasSystem);
}

// ---------------------------------------------------------------------------------------------
// Commands
// ---------------------------------------------------------------------------------------------

void ParticleSystemEditor::AddEmitter()
{
    const Node* node = GetSelectedNode();
    EditableParticleSystem* system =
        node && node->system ? node->system : (m_systems.empty() ? nullptr : &m_systems.front());
    if (!system)
    {
        return;
    }

    EmitterAsset& emitter = system->asset->AddEmitter(MakeEmitterName(*system->asset));
    FillDefaultEmitter(emitter);
    Restart(*system); // instances hold one emitter instance per asset emitter

    Report(tr("Added emitter '%1' to '%2'").arg(ToQString(emitter.name), ToQString(system->name)));
    const Node select{ NodeKind::Emitter, system, &emitter };
    RebuildTree(&select);
}

void ParticleSystemEditor::ShowAddModuleMenu()
{
    const Node* node = GetSelectedNode();
    if (!node || !node->emitter)
    {
        return;
    }

    auto* menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    menu->setToolTipsVisible(true);
    const std::span<const ModuleType> types = GetModuleTypes();
    for (size_t i = 0; i < types.size(); ++i)
    {
        if (i == 0 || types[i].stage != types[i - 1].stage)
        {
            menu->addSection(StageName(types[i].stage));
        }
        QAction* action = menu->addAction(ToQString(types[i].name));
        // A paragraph wraps in the tooltip; plain text would be one long line.
        action->setToolTip(QStringLiteral("<p>%1</p>").arg(ToQString(types[i].description).toHtmlEscaped()));
        connect(action, &QAction::triggered, this, [this, i] { AddModule(static_cast<int>(i)); });
    }
    // popup(), not exec(): the web build has no nested event loops.
    menu->popup(m_addModuleButton->mapToGlobal(QPoint(0, m_addModuleButton->height())));
}

void ParticleSystemEditor::AddModule(int typeIndex)
{
    const Node* node = GetSelectedNode();
    const std::span<const ModuleType> types = GetModuleTypes();
    if (!node || !node->emitter || typeIndex < 0 || typeIndex >= static_cast<int>(types.size()))
    {
        return;
    }

    const ModuleType& type = types[static_cast<size_t>(typeIndex)];
    EditableParticleSystem* system = node->system;
    EmitterAsset* emitter = node->emitter;
    EmitterModule* module = emitter->AddModule(type.create());

    Report(tr("Added %1 to '%2'").arg(ToQString(type.name), ToQString(emitter->name)));
    const Node select{ NodeKind::Module, system, emitter, type.stage, module };
    RebuildTree(&select);
}

void ParticleSystemEditor::ChangeRendererType(EditableParticleSystem* system, EmitterAsset* emitter, int typeIndex)
{
    // Only while the renderer is still shown: the emitter exists and the user is looking at it.
    const std::span<const RendererType> types = GetRendererTypes();
    if (m_shown.kind != NodeKind::Renderer || m_shown.emitter != emitter || typeIndex < 0 ||
        typeIndex >= static_cast<int>(types.size()) || GetRendererTypeIndex(*emitter->renderer) == typeIndex)
    {
        return;
    }

    // The property rows reference the renderer that is about to be replaced.
    m_table->Clear();
    const RendererDesc& renderer = emitter->ChangeRendererType(types[static_cast<size_t>(typeIndex)]);
    Report(tr("'%1' is now drawn as %2").arg(ToQString(emitter->name), ToQString(renderer.GetTypeName())));
    const Node select{ NodeKind::Renderer, system, emitter };
    RebuildTree(&select);
}

void ParticleSystemEditor::RemoveSelected()
{
    const Node* selected = GetSelectedNode();
    if (!selected || selected->kind == NodeKind::Renderer || selected->kind == NodeKind::Stage ||
        selected->kind == NodeKind::Camera || selected->kind == NodeKind::Lighting)
    {
        return;
    }
    const Node node = *selected;
    ReleaseSelection();

    if (node.kind == NodeKind::System)
    {
        RemoveSystem(*node.system);
    }
    else if (node.kind == NodeKind::Module)
    {
        const QString name = ToQString(node.module->GetTypeName());
        node.emitter->RemoveModule(node.module);
        Report(tr("Removed %1 from '%2'").arg(name, ToQString(node.emitter->name)));
        const Node select{ NodeKind::Stage, node.system, node.emitter, node.stage };
        RebuildTree(&select);
    }
    else
    {
        const QString name = ToQString(node.emitter->name);
        node.system->asset->RemoveEmitter(node.emitter);
        Restart(*node.system); // its emitter instances point at the asset's emitters
        Report(tr("Removed emitter '%1'").arg(name));
        const Node select{ NodeKind::System, node.system };
        RebuildTree(&select);
    }
}

void ParticleSystemEditor::ReleaseSelection()
{
    m_table->Clear();
    m_gizmo.ClearTarget();
    m_shown = {};
}

void ParticleSystemEditor::RestartSelected()
{
    if (const Node* node = GetSelectedNode(); node && node->system)
    {
        Restart(*node->system);
        Report(tr("Restarted '%1'").arg(ToQString(node->system->name)));
    }
}

void ParticleSystemEditor::Restart(EditableParticleSystem& system)
{
    system.component->Restart();
}

void ParticleSystemEditor::ApplyPlacement(EditableParticleSystem& system)
{
    Transform transform = system.object->GetLocalTransform();
    transform.position = system.position;
    transform.rotation = Quat::FromEulerDegrees(system.rotationDegrees);
    system.object->SetLocalTransform(transform);
    system.object->SetName(system.name);
    system.asset->name = system.name; // the name saved with the asset
}

// ---------------------------------------------------------------------------------------------
// Files
// ---------------------------------------------------------------------------------------------

void ParticleSystemEditor::ImportSystem()
{
    // The browser's (web) or the system's (desktop) file picker; the contents arrive later.
    QFileDialog::getOpenFileContent(
        tr("Particle systems (*.xml);;All files (*)"),
        [this, guard = QPointer<ParticleSystemEditor>(this)](const QString& fileName, const QByteArray& content) {
            if (guard.isNull() || fileName.isEmpty())
            {
                return; // cancelled
            }

            // Embedded image files are decoded with Qt, like textures picked in the table.
            ParticleSystemLoadResult result =
                LoadParticleSystemXml(std::string_view(content.constData(), static_cast<size_t>(content.size())),
                                      GetImageDecoder());
            if (!result.asset)
            {
                Report(tr("Cannot import '%1': %2").arg(fileName, QString::fromStdString(result.error)));
                return;
            }

            for (const std::string& warning : result.warnings)
            {
                qWarning().noquote() << "Import" << fileName << ":" << QString::fromStdString(warning);
            }
            const QString name = ToQString(result.asset->name);
            const qsizetype emitters = static_cast<qsizetype>(result.asset->emitters.size());
            AddSystem(std::move(result.asset));

            QString message = tr("Imported '%1' from %2: %n emitter(s)", nullptr, static_cast<int>(emitters))
                                  .arg(name, fileName);
            if (!result.warnings.empty())
            {
                message += tr(", %n warning(s) (see the console). First: %1", nullptr,
                              static_cast<int>(result.warnings.size()))
                               .arg(QString::fromStdString(result.warnings.front()));
            }
            Report(message);
        },
        this);
}

std::string ParticleSystemEditor::SaveScene() const
{
    return SaveSceneFile(m_systems);
}

bool ParticleSystemEditor::OpenScene(std::string_view xml, const QString& source)
{
    // Loaded next to the old systems first: if the file cannot be read, nothing changes.
    SceneFileLoadResult loaded = LoadSceneFile(m_scene, xml);
    if (!loaded.ok)
    {
        Report(tr("Cannot open the scene %1: %2").arg(source, QString::fromStdString(loaded.error)));
        return false;
    }
    for (const std::string& warning : loaded.warnings)
    {
        qWarning().noquote() << "Scene" << source << ":" << QString::fromStdString(warning);
    }

    ReleaseSelection();
    // The old systems go with their objects (meshes included); a system under another one goes
    // with the object at the top.
    std::vector<SceneObject*> roots;
    for (const EditableParticleSystem& system : m_systems)
    {
        SceneObject* root = system.object;
        while (root->GetParent() != nullptr)
        {
            root = root->GetParent();
        }
        if (std::ranges::find(roots, root) == roots.end())
        {
            roots.push_back(root);
        }
    }
    m_systems.clear();
    for (SceneObject* root : roots)
    {
        m_scene.DestroyObject(*root);
    }
    for (EditableParticleSystem& system : loaded.systems)
    {
        m_systems.push_back(std::move(system));
    }
    RebuildTree();

    QString message = tr("Opened the scene %1: %n particle system(s)", nullptr, static_cast<int>(m_systems.size()))
                          .arg(source);
    if (!loaded.warnings.empty())
    {
        message += tr(", %n warning(s) (see the console). First: %1", nullptr,
                      static_cast<int>(loaded.warnings.size()))
                       .arg(QString::fromStdString(loaded.warnings.front()));
    }
    Report(message);
    emit SceneOpened();
    return true;
}

void ParticleSystemEditor::OpenSceneFromFile()
{
    QFileDialog::getOpenFileContent(
        tr("Scenes (*.xml);;All files (*)"),
        [this, guard = QPointer<ParticleSystemEditor>(this)](const QString& fileName, const QByteArray& content) {
            if (!guard.isNull() && !fileName.isEmpty())
            {
                OpenScene(std::string_view(content.constData(), static_cast<size_t>(content.size())), fileName);
            }
        },
        this);
}

void ParticleSystemEditor::SaveSceneToFile()
{
    const std::string xml = SaveScene();
    const QString fileName = QStringLiteral("scene.xml");
    // Web: the browser saves (or asks where to save) the file; desktop: a save dialog.
    QFileDialog::saveFileContent(QByteArray(xml.data(), static_cast<qsizetype>(xml.size())), fileName, this);
    Report(tr("Saved the scene as %1 (%2 KB): %n particle system(s)", nullptr, static_cast<int>(m_systems.size()))
               .arg(fileName)
               .arg((xml.size() + 1023) / 1024));
}

// ---------------------------------------------------------------------------------------------
// Systems in the scene
// ---------------------------------------------------------------------------------------------

void ParticleSystemEditor::AddNewSystem()
{
    // A unique "Particle System N" name among the systems in the panel.
    std::string name;
    for (int index = 1;; ++index)
    {
        name = "Particle System " + std::to_string(index);
        if (std::ranges::none_of(m_systems, [&name](const EditableParticleSystem& s) { return s.name == name; }))
        {
            break;
        }
    }

    auto asset = std::make_shared<ParticleSystemAsset>();
    asset->name = name;
    FillDefaultEmitter(asset->AddEmitter("Emitter 1"));

    const EditableParticleSystem& system = AddSystem(std::move(asset));
    Report(tr("Added particle system '%1' at (%2, %3, %4)")
               .arg(ToQString(system.name))
               .arg(system.position.x)
               .arg(system.position.y)
               .arg(system.position.z));
}

EditableParticleSystem& ParticleSystemEditor::AddSystem(std::shared_ptr<ParticleSystemAsset> asset)
{
    return AddSystemAt(std::move(asset), FindFreePosition());
}

EditableParticleSystem& ParticleSystemEditor::AddSystemAt(std::shared_ptr<ParticleSystemAsset> asset,
                                                          const Float3& position)
{
    if (asset->name.empty())
    {
        asset->name = "Particle System";
    }
    SceneObject& object = m_scene.CreateObject(asset->name);
    object.SetLocalTransform({ .position = position });

    EditableParticleSystem& system = m_systems.emplace_back();
    system.object = &object;
    system.component = &object.AddComponent<ParticleSystemComponent>(asset, m_nextSeed++);
    system.asset = std::move(asset);
    system.name = system.asset->name;
    system.position = position;

    const Node select{ NodeKind::System, &system };
    RebuildTree(&select);
    return system;
}

EditableParticleSystem* ParticleSystemEditor::FindSystem(std::string_view name)
{
    const auto it = std::ranges::find(m_systems, name, &EditableParticleSystem::name);
    return it != m_systems.end() ? &*it : nullptr;
}

void ParticleSystemEditor::ReplaceAsset(EditableParticleSystem& system, std::shared_ptr<ParticleSystemAsset> asset)
{
    ReleaseSelection();
    system.component->SetAsset(asset);
    system.name = asset->name;
    system.object->SetName(system.name);
    system.asset = std::move(asset);

    const Node select{ NodeKind::System, &system };
    RebuildTree(&select);
}

void ParticleSystemEditor::DeleteSystem(EditableParticleSystem& system)
{
    ReleaseSelection();
    RemoveSystem(system);
}

Float3 ParticleSystemEditor::FindFreePosition() const
{
    // Rows of five in front of the demo row (z = 0), on its columns: the first spot no
    // system stands near.
    for (int slot = 0;; ++slot)
    {
        const Float3 position = { -5.0f + 2.5f * static_cast<float>(slot % 5), 0.0f,
                                  2.5f + 2.5f * static_cast<float>(slot / 5) };
        const bool taken = std::ranges::any_of(m_systems, [&position](const EditableParticleSystem& system) {
            return Length(system.object->GetWorldTransform().position - position) < 1.0f;
        });
        if (!taken)
        {
            return position;
        }
    }
}

void ParticleSystemEditor::RemoveSystem(EditableParticleSystem& system)
{
    const QString name = ToQString(system.name);

    // The neighbour to select afterwards: the next system, else the previous one.
    auto it = std::ranges::find_if(m_systems, [&system](const EditableParticleSystem& s) { return &s == &system; });
    EditableParticleSystem* neighbour = nullptr;
    if (it != m_systems.end() && std::next(it) != m_systems.end())
    {
        neighbour = &*std::next(it);
    }
    else if (it != m_systems.begin())
    {
        neighbour = &*std::prev(it);
    }

    // Destroying the object destroys its children too: drop every system in that subtree.
    SceneObject* root = system.object;
    const auto inSubtree = [root](const EditableParticleSystem& s) {
        for (const SceneObject* object = s.object; object; object = object->GetParent())
        {
            if (object == root)
            {
                return true;
            }
        }
        return false;
    };
    if (neighbour && inSubtree(*neighbour))
    {
        neighbour = nullptr; // a child of the removed object goes too: select nothing
    }
    const size_t removed = std::erase_if(m_systems, inSubtree);
    m_scene.DestroyObject(*root);

    Report(removed > 1 ? tr("Removed particle system '%1' and %n child system(s) from the scene", nullptr,
                            static_cast<int>(removed - 1))
                             .arg(name)
                       : tr("Removed particle system '%1' from the scene").arg(name));

    if (neighbour)
    {
        const Node select{ NodeKind::System, neighbour };
        RebuildTree(&select);
    }
    else
    {
        RebuildTree();
    }
}

void ParticleSystemEditor::ExportSelected()
{
    const Node* node = GetSelectedNode();
    if (!node || !node->system)
    {
        return;
    }
    const EditableParticleSystem& system = *node->system;
    const std::string xml = SaveParticleSystemXml(*system.asset);

    // A file name from the system name: letters, digits, '-' and '_' only.
    QString fileName;
    for (const QChar c : ToQString(system.asset->name))
    {
        fileName += c.isLetterOrNumber() || c == u'-' || c == u'_' ? c : QChar(u'_');
    }
    if (fileName.isEmpty())
    {
        fileName = QStringLiteral("particle_system");
    }
    fileName += QStringLiteral(".xml");

    // Web: the browser saves (or asks where to save) the file; desktop: a save dialog.
    QFileDialog::saveFileContent(QByteArray(xml.data(), static_cast<qsizetype>(xml.size())), fileName, this);
    Report(tr("Exported '%1' as %2 (%3 KB)")
               .arg(ToQString(system.asset->name), fileName)
               .arg((xml.size() + 1023) / 1024));
}

void ParticleSystemEditor::Report(const QString& message)
{
    emit MessageReported(message);
}
