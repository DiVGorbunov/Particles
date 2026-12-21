#pragma once

#include "EditableParticleSystem.h"

#include <QWidget>

#include <list>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

class ParameterTable;
class QLabel;
class QPushButton;
class QTreeWidget;
class QTimer;
class QTreeWidgetItem;
class ViewportGizmo;

namespace particles {
class EmitterAsset;
class EmitterModule;
class Scene;
} // namespace particles

// Left-panel editor of the scene's particle systems:
//   tree        system > emitter > Renderer and Spawn / Initialize / Update > modules
//               (a module's check box enables or disables it);
//   properties  the selected node's parameters as a table of editor widgets;
//   buttons     open a scene file in place of every system, save them all as one; add a
//               particle system to the scene, import one from an XML file, export the
//               selected one to XML; add an emitter, add a module, remove the selection
//               (a system leaves the scene), restart a system.
// Edits change the assets in place, so the running systems react at once; changes that
// invalidate running particles (emitters added or removed, capacity, simulation space)
// restart the system.
class ParticleSystemEditor final : public QWidget
{
    Q_OBJECT

public:
    // `scene` receives the systems added or imported in the panel and loses the removed ones.
    // `gizmo` moves the selected system or emitter in the viewport.
    ParticleSystemEditor(particles::Scene& scene, ViewportGizmo& gizmo, std::vector<EditableParticleSystem> systems,
                         QWidget* parent = nullptr);
    ~ParticleSystemEditor() override;

    // For EditorAutomation: what the panel's buttons do, by name instead of by selection.
    const std::list<EditableParticleSystem>& GetSystems() const { return m_systems; }
    // The first system of that name, or nullptr.
    EditableParticleSystem* FindSystem(std::string_view name);
    // Plays `asset` in place of what `system` played, where it stands, and selects it.
    void ReplaceAsset(EditableParticleSystem& system, std::shared_ptr<particles::ParticleSystemAsset> asset);
    EditableParticleSystem& AddSystemAt(std::shared_ptr<particles::ParticleSystemAsset> asset,
                                        const particles::Float3& position);
    void DeleteSystem(EditableParticleSystem& system);

    // Every system as a scene file (SceneFile.h).
    std::string SaveScene() const;
    // Replaces every system with those of a scene file; `source` names it in messages. False
    // (and nothing changed) when the file cannot be read.
    bool OpenScene(std::string_view xml, const QString& source);

signals:
    void MessageReported(const QString& message);
    // The systems were replaced by those of a scene file.
    void SceneOpened();

private:
    enum class NodeKind
    {
        System,
        Emitter,
        Renderer,
        Stage,
        Module,
        Camera,   // the scene camera's post-processing
        Lighting, // the scene's lighting
    };

    // What a tree item stands for. Indexed by the item's Qt::UserRole data.
    struct Node
    {
        NodeKind kind = NodeKind::System;
        EditableParticleSystem* system = nullptr;
        particles::EmitterAsset* emitter = nullptr;
        particles::ModuleStage stage = particles::ModuleStage::Spawn;
        particles::EmitterModule* module = nullptr;
    };

    void RebuildTree(const Node* select = nullptr);
    QTreeWidgetItem* AddItem(QTreeWidgetItem* parent, const QString& text, const Node& node);
    const Node* GetSelectedNode() const;

    void OnSelectionChanged();
    // Fills the property table for `node` (again after the gizmo moved it).
    void ShowProperties(const Node& node);
    // Points the gizmo at the selected system or emitter, or hides it.
    void UpdateGizmoTarget(const Node* node);
    void OnItemChanged(QTreeWidgetItem* item);
    void OnParameterChanged();
    void UpdateButtons();

    void AddEmitter();
    void ShowAddModuleMenu();
    void AddModule(int typeIndex);
    void RemoveSelected();
    // Gives the emitter a renderer of type GetRendererTypes()[typeIndex] (sprite, ribbon, ...).
    void ChangeRendererType(EditableParticleSystem* system, particles::EmitterAsset* emitter, int typeIndex);
    void RestartSelected();
    // The table and the gizmo reference values of the selection: before these go away.
    void ReleaseSelection();
    void AddNewSystem();
    void RemoveSystem(EditableParticleSystem& system);
    void ImportSystem();
    void ExportSelected();
    void OpenSceneFromFile();
    void SaveSceneToFile();
    // Puts a system playing `asset` into the scene at a free spot and selects it.
    EditableParticleSystem& AddSystem(std::shared_ptr<particles::ParticleSystemAsset> asset);
    particles::Float3 FindFreePosition() const;

    static void Restart(EditableParticleSystem& system);
    static void ApplyPlacement(EditableParticleSystem& system);
    void Report(const QString& message);

    particles::Scene& m_scene;
    ViewportGizmo& m_gizmo;
    QTimer* m_tableRefresh = nullptr; // the table follows a gizmo drag a few times a second
    std::list<EditableParticleSystem> m_systems; // a list: nodes point into it while it changes
    uint64_t m_nextSeed = 100;
    std::vector<Node> m_nodes;
    Node m_shown;      // the node whose properties are in the table
    uint32_t m_shownCapacity = 0;
    uint8_t m_shownSpace = 0;
    uint8_t m_shownTarget = 0;

    QTreeWidget* m_tree = nullptr;
    QPushButton* m_addEmitterButton = nullptr;
    QPushButton* m_addModuleButton = nullptr;
    QPushButton* m_removeButton = nullptr;
    QPushButton* m_restartButton = nullptr;
    QPushButton* m_openSceneButton = nullptr;
    QPushButton* m_saveSceneButton = nullptr;
    QPushButton* m_addSystemButton = nullptr;
    QPushButton* m_importButton = nullptr;
    QPushButton* m_exportButton = nullptr;
    QLabel* m_propertiesTitle = nullptr;
    ParameterTable* m_table = nullptr;
};
