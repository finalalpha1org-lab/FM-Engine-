// ============================================================================
// FM Engine — Editor: Asset Browser UI (Step 26h)
// ----------------------------------------------------------------------------
// Interactive asset browser for FM Studio: drag-drop registration,
// preview thumbnails, and an import pipeline. Built on top of the
// existing AssetRegistry/AssetInspector data layer and the ImGui
// immediate-mode framework.
//
//   AssetBrowser   — main browser: grid/list view, drag-drop, preview,
//                    import pipeline, filtering by type, sorting.
//   AssetPreview   — thumbnail rendering (placeholder for texture/model
//                    previews; draws a colored rect with metadata).
//   AssetImport    — import pipeline: register assets from metadata
//                    (name, type, size, source path) with validation.
//
// No engine systems are modified — this is a new editor-side facility
// built on top of the existing AssetRegistry/AssetInspector APIs.
//
// License: MIT / FM Engine.
// ============================================================================
#pragma once

#include <editor/ImGui.h>
#include <editor/AssetInspector.h>

#include <algorithm>
#include <cstdio>
#include <map>
#include <sstream>
#include <string>
#include <vector>

namespace fm {

// ============================================================================
// Asset Preview
// ============================================================================

// Renders a preview thumbnail for an asset. Since we don't have a GPU
// texture in the headless editor, the preview draws a colored rectangle
// derived from the asset type, with the asset name as a label. In a
// real rendering context, this would upload the actual texture/model
// data to a GPU texture and draw it; here we produce a placeholder
// that still exercises the full draw-command pipeline.
struct AssetPreview {
    // Type-based preview colors (RGB).
    static void previewColor(AssetType type, unsigned char* r,
                             unsigned char* g, unsigned char* b) {
        switch (type) {
            case AssetType::Texture:      *r = 90; *g = 140; *b = 220; break;
            case AssetType::Material:     *r = 140; *g = 90; *b = 220; break;
            case AssetType::Shader:       *r = 90; *g = 200; *b = 140; break;
            case AssetType::AudioClip:    *r = 220; *g = 140; *b = 90; break;
            case AssetType::Scene:        *r = 140; *g = 200; *b = 90; break;
            case AssetType::PhysicsWorld: *r = 200; *g = 90; *b = 140; break;
            case AssetType::FlowGraph:    *r = 90; *g = 200; *b = 200; break;
            case AssetType::ScriptProgram:*r = 200; *g = 200; *b = 90; break;
            case AssetType::Buffer:       *r = 160; *g = 160; *b = 160; break;
            case AssetType::Custom:       *r = 200; *g = 160; *b = 100; break;
            default:                      *r = 100; *g = 100; *b = 100; break;
        }
    }

    // Draws a preview thumbnail for the given asset into the draw list.
    // x, y = top-left; w, h = dimensions.
    static void draw(ImGuiContext& ctx, const AssetMeta& asset,
                     float x, float y, float w, float h) {
        unsigned char r, g, b;
        previewColor(asset.type, &r, &g, &b);

        // Background.
        ctx.drawCommands.push_back(DrawCommand::makeRect(
            x, y, w, h, r, g, b, 255, true));

        // Border.
        ctx.drawCommands.push_back(DrawCommand::makeRect(
            x, y, w, 2, 255, 255, 255, 180, false));
        ctx.drawCommands.push_back(DrawCommand::makeRect(
            x, y + h - 2, w, 2, 255, 255, 255, 180, false));
        ctx.drawCommands.push_back(DrawCommand::makeRect(
            x, y, 2, h, 255, 255, 255, 180, false));
        ctx.drawCommands.push_back(DrawCommand::makeRect(
            x + w - 2, y, 2, h, 255, 255, 255, 180, false));

        // Label.
        ctx.drawCommands.push_back(DrawCommand::makeText(
            x + 4, y + h / 2 - 8, w - 8, 16,
            255, 255, 255, 255, asset.name));
    }
};

// ============================================================================
// Asset Import Pipeline
// ============================================================================

// Represents a single import operation in the pipeline.
struct AssetImport {
    std::string name;
    AssetType type = AssetType::Custom;
    std::size_t size = 0;
    std::string sourcePath;
    std::string extraInfo;
    bool valid = false;
    std::string error;

    // Validates the import request. Sets valid/error accordingly.
    void validate() {
        if (name.empty()) {
            valid = false;
            error = "Name is required";
            return;
        }
        valid = true;
        error.clear();
    }
};

// Asset import pipeline: validates, registers, and tracks imported assets.
class AssetImportPipeline {
public:
    explicit AssetImportPipeline(AssetRegistry& registry)
        : registry_(&registry) {}

    // Submit an import request. Validates and, if valid, registers the
    // asset. Returns the asset ID (0 if invalid or failed).
    uint32_t import(const std::string& name, AssetType type,
                    std::size_t size = 0,
                    const std::string& sourcePath = "",
                    const std::string& extraInfo = "") {
        AssetImport imp;
        imp.name = name;
        imp.type = type;
        imp.size = size;
        imp.sourcePath = sourcePath;
        imp.extraInfo = extraInfo;
        imp.validate();

        if (!imp.valid) {
            lastError_ = imp.error;
            return 0;
        }

        lastError_.clear();
        uint32_t id = registry_->registerAsset(
            name, type, size, sourcePath, extraInfo);
        ++importCount_;
        return id;
    }

    // Import from an AssetImport struct directly.
    uint32_t import(const AssetImport& imp) {
        return import(imp.name, imp.type, imp.size,
                      imp.sourcePath, imp.extraInfo);
    }

    // Batch import: import multiple assets, return the count of successful imports.
    std::size_t batchImport(const std::vector<AssetImport>& imports) {
        std::size_t count = 0;
        for (const auto& imp : imports) {
            if (import(imp) != 0)
                ++count;
        }
        return count;
    }

    // Get the last error message (empty if last import succeeded).
    const std::string& lastError() const { return lastError_; }

    // Get the total number of imports performed.
    int importCount() const { return importCount_; }

    // Reset the import count and error state.
    void reset() {
        importCount_ = 0;
        lastError_.clear();
    }

private:
    AssetRegistry* registry_ = nullptr;
    int importCount_ = 0;
    std::string lastError_;
};

// ============================================================================
// Asset Browser
// ============================================================================

// The main asset browser UI. Provides grid/list view, drag-drop
// registration, preview thumbnails, type filtering, and sorting.
class AssetBrowser {
public:
    enum class ViewMode { Grid, List };
    enum class SortMode { Name, Size, Type, Id };

    explicit AssetBrowser(AssetRegistry& registry)
        : registry_(&registry), pipeline_(registry) {}

    // ---- Drag-drop ----

    // Registers a drop event: creates an asset from the drop metadata.
    // Returns the asset ID (0 if invalid).
    uint32_t handleDrop(const std::string& name, AssetType type,
                        std::size_t size = 0,
                        const std::string& sourcePath = "") {
        return pipeline_.import(name, type, size, sourcePath, "dropped");
    }

    // Handles a drag-start for an existing asset (used for dragging
    // assets from the browser to other panels). Returns true if the
    // asset is valid for dragging.
    bool handleDragStart(uint32_t assetId) {
        const AssetMeta* meta = registry_->findById(assetId);
        if (meta) {
            dragId_ = assetId;
            return true;
        }
        return false;
    }

    // Returns the asset currently being dragged (0 if none).
    uint32_t dragId() const { return dragId_; }

    // Clears the drag state.
    void endDrag() { dragId_ = 0; }

    // ---- View mode ----

    void setViewMode(ViewMode mode) { viewMode_ = mode; }
    ViewMode viewMode() const { return viewMode_; }

    // ---- Sort ----

    void setSortMode(SortMode mode) { sortMode_ = mode; }
    SortMode sortMode() const { return sortMode_; }

    // ---- Filtering ----

    // Sets the type filter (AssetType::Unknown = show all).
    void setFilterType(AssetType type) { filterType_ = type; }
    AssetType filterType() const { return filterType_; }

    // ---- Import ----

    AssetImportPipeline& pipeline() { return pipeline_; }
    const AssetImportPipeline& pipeline() const { return pipeline_; }

    // Imports an asset directly (delegates to pipeline).
    uint32_t importAsset(const std::string& name, AssetType type,
                         std::size_t size = 0,
                         const std::string& sourcePath = "") {
        return pipeline_.import(name, type, size, sourcePath, "");
    }

    // ---- Rendering ----

    // Returns the filtered + sorted asset list for rendering.
    std::vector<AssetMeta> getDisplayAssets() const {
        std::vector<AssetMeta> assets = registry_->listAssets();

        // Filter.
        if (filterType_ != AssetType::Unknown) {
            assets.erase(
                std::remove_if(assets.begin(), assets.end(),
                    [this](const AssetMeta& a) {
                        return a.type != filterType_;
                    }),
                assets.end());
        }

        // Sort.
        switch (sortMode_) {
            case SortMode::Name:
                std::sort(assets.begin(), assets.end(),
                    [](const AssetMeta& a, const AssetMeta& b) {
                        return a.name < b.name;
                    });
                break;
            case SortMode::Size:
                std::sort(assets.begin(), assets.end(),
                    [](const AssetMeta& a, const AssetMeta& b) {
                        return a.size > b.size;
                    });
                break;
            case SortMode::Type:
                std::sort(assets.begin(), assets.end(),
                    [](const AssetMeta& a, const AssetMeta& b) {
                        return static_cast<int>(a.type) <
                               static_cast<int>(b.type);
                    });
                break;
            case SortMode::Id:
                std::sort(assets.begin(), assets.end(),
                    [](const AssetMeta& a, const AssetMeta& b) {
                        return a.id < b.id;
                    });
                break;
        }

        return assets;
    }

    // Renders the asset browser panel via ImGui. Draws the toolbar
    // (view mode, sort, filter), the asset grid or list, and preview
    // thumbnails. Returns true if the panel was drawn.
    bool render(ImGuiContext& ctx,
                const std::string& panelName = "Asset Browser") {
        if (!ImGui::begin(ctx, panelName)) return false;

        auto win = ctx.windows[panelName];

        // ---- Toolbar ----
        // View mode toggle.
        if (ImGui::button(ctx, viewMode_ == ViewMode::Grid ? "Grid View" : "List View", true)) {
            viewMode_ = (viewMode_ == ViewMode::Grid)
                ? ViewMode::List : ViewMode::Grid;
        }

        // Sort buttons.
        static const char* sortLabels[] = {"Sort: Name", "Sort: Size", "Sort: Type", "Sort: Id"};
        for (int i = 0; i < 4; ++i) {
            if (ImGui::button(ctx, sortLabels[i], true)) {
                setSortMode(static_cast<SortMode>(i));
            }
        }

        // Filter type buttons.
        if (ImGui::button(ctx, "Filter: All", true)) {
            setFilterType(AssetType::Unknown);
        }

        ImGui::spacing(ctx);

        // ---- Asset display ----
        auto assets = getDisplayAssets();

        // Grid layout parameters.
        float cellW = 120.0f;
        float cellH = 100.0f;
        float startX = win.posX + ctx.padding;
        float startY = win.posY + win.sizeY + ctx.padding;
        float contentW = win.sizeX - ctx.padding * 2;
        int cols = static_cast<int>(contentW / cellW);
        if (cols < 1) cols = 1;

        if (viewMode_ == ViewMode::Grid) {
            // Draw grid of thumbnails.
            for (std::size_t i = 0; i < assets.size(); ++i) {
                int col = static_cast<int>(i) % cols;
                int row = static_cast<int>(i) / cols;
                float x = startX + col * cellW;
                float y = startY + row * (cellH + 8.0f);

                AssetPreview::draw(ctx, assets[i], x, y, cellW, cellH);

                // Drag handle button.
                if (ImGui::button(ctx, "Drag", true)) {
                    handleDragStart(assets[i].id);
                }
            }
        } else {
            // List view: name, type, size, source.
            for (const auto& a : assets) {
                std::ostringstream label;
                label << a.name << "  [" << typeName(a.type) << "]  "
                      << a.size << "B";
                ctx.pushId(ctx.getId(label.str() + panelName));
                ImGui::button(ctx, label.str().c_str(), true);
            }
        }

        // ---- Summary ----
        ImGui::separator(ctx);
        std::ostringstream summary;
        summary << "Assets: " << assets.size()
                << "  Imports: " << pipeline_.importCount();
        if (!pipeline_.lastError().empty()) {
            summary << "  Error: " << pipeline_.lastError();
        }
        ctx.drawCommands.push_back(DrawCommand::makeText(
            win.posX + ctx.padding, win.posY + win.sizeY + ctx.padding,
            0, 16, 180, 180, 180, 255, summary.str()));

        ImGui::end(ctx);
        return true;
    }

    // Returns the type name string for an AssetType.
    static const char* typeName(AssetType type) {
        switch (type) {
            case AssetType::Texture:       return "Texture";
            case AssetType::Material:      return "Material";
            case AssetType::Shader:        return "Shader";
            case AssetType::AudioClip:     return "Audio";
            case AssetType::Scene:         return "Scene";
            case AssetType::PhysicsWorld:  return "Physics";
            case AssetType::FlowGraph:     return "Flow";
            case AssetType::ScriptProgram: return "Script";
            case AssetType::Buffer:        return "Buffer";
            case AssetType::Custom:        return "Custom";
            default:                       return "Unknown";
        }
    }

private:
    AssetRegistry* registry_ = nullptr;
    AssetImportPipeline pipeline_;

    ViewMode viewMode_ = ViewMode::Grid;
    SortMode sortMode_ = SortMode::Name;
    AssetType filterType_ = AssetType::Unknown;
    uint32_t dragId_ = 0;
};

} // namespace fm
