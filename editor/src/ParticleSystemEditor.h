#pragma once

#include "EditableParticleSystem.h"

#include <QWidget>

#include <vector>

class ParameterTable;
class QLabel;
class QPushButton;
class QTreeWidget;
class QTreeWidgetItem;

namespace particles {
class EmitterAsset;
class EmitterModule;
} // namespace particles

// Left-panel editor of the scene's particle systems:
//   tree        system > emitter > Renderer and Spawn / Initialize / Update > modules
//               (a module's check box enables or disables it);
//   properties  the selected node's parameters as a table of editor widgets;
//   buttons     add an emitter, add a module, remove the selection, restart a system.
// Edits change the assets in place, so the running systems react at once; changes that
// invalidate running particles (emitters added or removed, capacity, simulation space)
// restart the system.
class ParticleSystemEditor final : public QWidget
{
    Q_OBJECT

public:
    ParticleSystemEditor(std::vector<EditableParticleSystem> systems, QWidget* parent = nullptr);
    ~ParticleSystemEditor() override;

signals:
    void MessageReported(const QString& message);

private:
    enum class NodeKind
    {
        System,
        Emitter,
        Renderer,
        Stage,
        Module,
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
    void OnItemChanged(QTreeWidgetItem* item);
    void OnParameterChanged();
    void UpdateButtons();

    void AddEmitter();
    void ShowAddModuleMenu();
    void AddModule(int typeIndex);
    void RemoveSelected();
    void RestartSelected();

    static void Restart(EditableParticleSystem& system);
    static void ApplyPlacement(EditableParticleSystem& system);
    void Report(const QString& message);

    std::vector<EditableParticleSystem> m_systems;
    std::vector<Node> m_nodes;
    Node m_shown;      // the node whose properties are in the table
    uint32_t m_shownCapacity = 0;
    uint8_t m_shownSpace = 0;

    QTreeWidget* m_tree = nullptr;
    QPushButton* m_addEmitterButton = nullptr;
    QPushButton* m_addModuleButton = nullptr;
    QPushButton* m_removeButton = nullptr;
    QPushButton* m_restartButton = nullptr;
    QLabel* m_propertiesTitle = nullptr;
    ParameterTable* m_table = nullptr;
};
