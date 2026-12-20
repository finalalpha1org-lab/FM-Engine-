// ============================================================================
// FM Engine — Editor: Panel Rendering Helpers (Step 22)
// ----------------------------------------------------------------------------
// ImGui rendering helpers for the existing editor panels (Hierarchy,
// Scene Inspector, Asset Inspector). These are free functions that take
// the panel objects and an ImGuiContext, and draw the panel content.
// The data/logic lives in the panel classes; this file provides the
// immediate-mode rendering layer on top.
//
// No engine systems are modified — this is a new editor-side facility
// built on top of the existing inspector APIs and ImGui.
// ============================================================================
#pragma once

#include <editor/ImGui.h>
#include <editor/HierarchyEditor.h>
#include <editor/SceneInspector.h>
#include <editor/AssetInspector.h>

#include <cstdio>
#include <sstream>
#include <string>

namespace fm {

// ============================================================================
// Hierarchy Panel
// ============================================================================

// Renders the hierarchy panel: entity tree with names and create/delete
// controls. Uses SceneInspector for the entity list (HierarchyEditor
// owns create/delete/rename/reparent commands). Returns true if drawn.
inline bool renderHierarchyPanel(ImGuiContext& imgui, HierarchyEditor& hier,
                                SceneInspector& insp,
                                const std::string& panelName = "Hierarchy") {
    if (!ImGui::begin(imgui, panelName)) return false;

    // Toolbar: create entity button.
    if (ImGui::button(imgui, "+ Create Entity", true)) {
        hier.createNode("Entity");
    }

    ImGui::spacing(imgui);

    // List entities from SceneInspector.
    auto entities = insp.listEntities();
    for (const auto& node : entities) {
        std::string label = node.name.empty()
            ? "Entity " + std::to_string(node.entity.index)
            : node.name;

        if (node.hasParent) {
            // Indent with depth.
            label = std::string(node.depth * 2, ' ') + label;
        }

        imgui.pushId(imgui.getId(label + panelName));
        ImGui::button(imgui, label.c_str(), true);

        // Delete button.
        if (ImGui::button(imgui, "Del", true)) {
            hier.deleteNode(node.entity);
        }
    }

    // Summary.
    ImGui::separator(imgui);
    auto win = imgui.windows[panelName];
    std::ostringstream summary;
    summary << "Entities: " << entities.size();
    imgui.drawCommands.push_back(DrawCommand::makeText(
        win.posX + imgui.padding, win.posY + win.sizeY + imgui.padding,
        0, 16, 180, 180, 180, 255, summary.str()));

    ImGui::end(imgui);
    return true;
}

// ============================================================================
// Scene Inspector Panel
// ============================================================================

// Renders the scene inspector panel: scene meta, hierarchy stats,
// entity list with positions, and validation summary. Returns true if drawn.
inline bool renderSceneInspectorPanel(ImGuiContext& imgui, SceneInspector& insp,
                                      const std::string& panelName = "Scene Inspector") {
    if (!ImGui::begin(imgui, panelName)) return false;

    auto meta = insp.meta();
    auto stats = insp.hierarchyStats();

    // Scene meta header.
    auto win = imgui.windows[panelName];
    std::ostringstream metaText;
    metaText << "Entities: " << meta.entityCount
             << "  Prefabs: " << meta.prefabCount
             << "  Roots: " << stats.rootCount;
    imgui.drawCommands.push_back(DrawCommand::makeText(
        win.posX + imgui.padding, win.posY + win.sizeY + imgui.padding,
        0, 16, 220, 220, 220, 255, metaText.str()));

    ImGui::separator(imgui);

    // Entity list.
    auto entities = insp.listEntities();
    for (const auto& e : entities) {
        std::string label = e.name.empty()
            ? "Entity " + std::to_string(e.entity.index)
            : e.name;
        if (e.hasParent) label = std::string(e.depth * 2, ' ') + label;

        imgui.pushId(imgui.getId(label + panelName));
        ImGui::button(imgui, label.c_str(), true);

        // Position info.
        std::ostringstream posText;
        posText << "  (" << e.position.x << ", "
                << e.position.y << ", "
                << e.position.z << ")";
        imgui.drawCommands.push_back(DrawCommand::makeText(
            win.posX + imgui.padding, win.posY + win.sizeY + imgui.padding,
            0, 14, 150, 150, 150, 255, posText.str()));
    }

    ImGui::separator(imgui);

    // Validation summary.
    auto report = insp.validate();
    std::ostringstream valText;
    valText << "Validation: " << report.issues.size() << " issue(s)";
    imgui.drawCommands.push_back(DrawCommand::makeText(
        win.posX + imgui.padding, win.posY + win.sizeY + imgui.padding,
        0, 16, 200, 200, 200, 255, valText.str()));

    ImGui::end(imgui);
    return true;
}

// ============================================================================
// Asset Inspector Panel
// ============================================================================

// Renders the asset inspector panel: asset list, type stats, and
// import button. Returns true if drawn.
inline bool renderAssetInspectorPanel(ImGuiContext& imgui, AssetInspector& insp,
                                      const std::string& panelName = "Assets") {
    if (!ImGui::begin(imgui, panelName)) return false;

    // Import button (registers a demo asset).
    if (ImGui::button(imgui, "+ Import Asset", true)) {
        insp.registry().registerAsset("New Asset", AssetType::Custom,
                                      0, "", "imported");
    }

    ImGui::spacing(imgui);

    // Asset stats.
    auto stats = insp.stats();
    auto win = imgui.windows[panelName];
    std::ostringstream statsText;
    statsText << "Total: " << stats.totalAssets
              << "  Size: " << stats.totalSize << "B";
    imgui.drawCommands.push_back(DrawCommand::makeText(
        win.posX + imgui.padding, win.posY + win.sizeY + imgui.padding,
        0, 16, 200, 200, 200, 255, statsText.str()));

    ImGui::separator(imgui);

    // Asset list.
    auto assets = insp.listAssets();
    for (const auto& a : assets) {
        std::string typeName;
        switch (a.type) {
            case AssetType::Texture:       typeName = "Texture"; break;
            case AssetType::Material:      typeName = "Material"; break;
            case AssetType::Shader:        typeName = "Shader"; break;
            case AssetType::AudioClip:     typeName = "Audio"; break;
            case AssetType::Scene:         typeName = "Scene"; break;
            case AssetType::PhysicsWorld:  typeName = "Physics"; break;
            case AssetType::FlowGraph:     typeName = "Flow"; break;
            case AssetType::ScriptProgram: typeName = "Script"; break;
            case AssetType::Buffer:        typeName = "Buffer"; break;
            case AssetType::Custom:        typeName = "Custom"; break;
            default:                       typeName = "Unknown"; break;
        }
        std::string label = a.name + " [" + typeName + "]";

        imgui.pushId(imgui.getId(label + panelName));
        ImGui::button(imgui, label.c_str(), true);

        // Source path.
        if (!a.sourcePath.empty()) {
            imgui.drawCommands.push_back(DrawCommand::makeText(
                win.posX + imgui.padding, win.posY + win.sizeY + imgui.padding,
                0, 14, 120, 120, 120, 255, a.sourcePath));
        }
    }

    ImGui::end(imgui);
    return true;
}

} // namespace fm
