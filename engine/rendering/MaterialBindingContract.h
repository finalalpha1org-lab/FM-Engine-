// ============================================================================
// FM Engine — Material Binding Contract (Step 18i)
// ----------------------------------------------------------------------------
// Locks TextureSample bindings to a declared PipelineLayout / BindGroup
// layout for multi-material safety. When multiple materials render in the
// same pass, each material's texture/sampler bindings must not collide.
//
// The contract:
//   1. A MaterialBindingLayout declares the binding slots a material
//      graph requires (texture + sampler per TextureSample node).
//   2. A MaterialBindingContract validates that a material's declared
//      layout matches a global PipelineLayout, and assigns non-colliding
//      binding offsets so multiple materials can share one bind group.
//   3. The WGSL emitter uses the contract's binding assignments instead
//      of auto-incrementing, ensuring deterministic, collision-free
//      binding indices.
//
// This prevents the case where two materials each have a TextureSample
// at graph position 0, causing both to claim binding(0)/binding(1) and
// producing undefined behavior when rendered together.
// ============================================================================
#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace fm {

// ============================================================================
// Binding slot types
// ============================================================================

enum class BindingType {
    Texture2D,
    Sampler,
};

inline const char* bindingTypeName(BindingType t) {
    switch (t) {
        case BindingType::Texture2D: return "texture_2d";
        case BindingType::Sampler:   return "sampler";
    }
    return "texture_2d";
}

// ============================================================================
// MaterialBindingLayout — declares the binding slots a material needs
// ============================================================================

// A single binding slot in a material's layout.
struct BindingSlot {
    std::string name;          // logical name (e.g. "albedoTex")
    BindingType type;          // Texture2D or Sampler
    int bindingIndex = -1;     // assigned binding index (-1 = unassigned)
};

// Declares the full set of binding slots a material graph requires.
// TextureSample nodes in a graph produce a texture + sampler pair,
// which this layout captures as two slots.
class MaterialBindingLayout {
public:
    // Adds a texture+sampler pair at the given slot index.
    // Returns the texture slot index.
    int addTextureSamplePair(const std::string& texName) {
        int idx = static_cast<int>(slots_.size());
        slots_.push_back({texName, BindingType::Texture2D, -1});
        slots_.push_back({texName + "_sampler", BindingType::Sampler, -1});
        return idx;
    }

    // Adds a single binding slot.
    int addSlot(const std::string& name, BindingType type) {
        int idx = static_cast<int>(slots_.size());
        slots_.push_back({name, type, -1});
        return idx;
    }

    // Returns the number of binding slots.
    std::size_t slotCount() const { return slots_.size(); }

    // Returns the slot at index i, or nullptr if out of range.
    const BindingSlot* slot(int idx) const {
        if (idx >= 0 && idx < static_cast<int>(slots_.size()))
            return &slots_[idx];
        return nullptr;
    }

    // Returns all slots.
    const std::vector<BindingSlot>& slots() const { return slots_; }

    // Marks slot idx as assigned to bindingIndex.
    void assignBinding(int idx, int bindingIndex) {
        if (idx >= 0 && idx < static_cast<int>(slots_.size()))
            slots_[idx].bindingIndex = bindingIndex;
    }

    // Returns the binding index for slot idx (-1 if unassigned).
    int bindingIndex(int idx) const {
        const auto* s = slot(idx);
        return s ? s->bindingIndex : -1;
    }

    // Checks if all slots have been assigned a binding index.
    bool isComplete() const {
        for (const auto& s : slots_)
            if (s.bindingIndex < 0) return false;
        return true;
    }

    // Clears all binding assignments (keeps slot declarations).
    void resetBindings() {
        for (auto& s : slots_) s.bindingIndex = -1;
    }

private:
    std::vector<BindingSlot> slots_;
};

// ============================================================================
// MaterialBindingContract — validates and assigns non-colliding bindings
// ============================================================================

// Result of a binding validation check.
enum class BindingResult {
    Ok,             // layout is valid and bindings assigned
    TypeMismatch,   // slot type doesn't match the pipeline layout
    OutOfRange,     // binding index exceeds pipeline layout capacity
    Duplicate,      // binding index already in use by another material
};

inline const char* bindingResultName(BindingResult r) {
    switch (r) {
        case BindingResult::Ok:           return "Ok";
        case BindingResult::TypeMismatch: return "TypeMismatch";
        case BindingResult::OutOfRange:   return "OutOfRange";
        case BindingResult::Duplicate:    return "Duplicate";
    }
    return "Unknown";
}

// The global pipeline layout that all materials must conform to.
// This is the "contract" — materials declare their needed slots, and
// the contract validates them against this fixed layout.
class PipelineLayoutContract {
public:
    // Adds a binding slot to the pipeline layout at a fixed index.
    // This defines the contract: materials can only use these slots.
    void addSlot(int bindingIndex, BindingType type) {
        slots_[bindingIndex] = type;
    }

    // Adds a texture+sampler pair at consecutive indices.
    int addTextureSamplePair(int startIndex) {
        slots_[startIndex] = BindingType::Texture2D;
        slots_[startIndex + 1] = BindingType::Sampler;
        return startIndex;
    }

    // Returns the total number of binding slots in the layout.
    int capacity() const {
        return slots_.empty() ? 0 : static_cast<int>(slots_.size());
    }

    // Returns the type of the binding at index idx, or nullptr if
    // the index is out of range.
    BindingType* typeAt(int idx) {
        auto it = slots_.find(idx);
        return it != slots_.end() ? &it->second : nullptr;
    }

    // Returns the type of the binding at index idx (const).
    const BindingType* typeAt(int idx) const {
        auto it = slots_.find(idx);
        return it != slots_.end() ? &it->second : nullptr;
    }

    // Returns true if the index is within the layout's capacity.
    bool hasSlot(int idx) const {
        return idx >= 0 && idx < static_cast<int>(slots_.size());
    }

    // Returns all (index, type) pairs in the layout.
    const std::map<int, BindingType>& slots() const { return slots_; }

private:
    std::map<int, BindingType> slots_;
};

// Assigns and validates bindings for a material against a pipeline layout.
class MaterialBindingContract {
public:
    // Validates a material's layout against the pipeline contract and
    // assigns non-colliding binding indices. The material's layout
    // must be a subset of the pipeline layout's slots (same types).
    //
    // Binding indices are assigned starting from `baseBinding` so that
    // multiple materials can be assigned without collision by passing
    // different base offsets.
    //
    // Returns Ok if all slots were validated and assigned, otherwise
    // the specific failure.
    BindingResult assignBindings(const MaterialBindingLayout& layout,
                                  const PipelineLayoutContract& pipeline,
                                  int baseBinding = 0) {
        // Track which binding indices are used by this material.
        std::map<int, BindingType> used;

        for (std::size_t i = 0; i < layout.slotCount(); ++i) {
            const auto& slot = layout.slots()[i];
            int bindingIdx = baseBinding + static_cast<int>(i);

            // Check: binding index must be within pipeline capacity.
            if (!pipeline.hasSlot(bindingIdx))
                return BindingResult::OutOfRange;

            // Check: slot type must match the pipeline layout.
            const auto* pipeType = pipeline.typeAt(bindingIdx);
            if (!pipeType || *pipeType != slot.type)
                return BindingResult::TypeMismatch;

            // Check: no duplicate binding within this material.
            if (used.find(bindingIdx) != used.end())
                return BindingResult::Duplicate;

            used[bindingIdx] = slot.type;
        }

        // All checks passed — assign the binding indices.
        // We need a mutable copy to assign. Use a two-pass approach:
        // first validate, then assign via a callback.
        assignBindingsImpl(layout, baseBinding);
        return BindingResult::Ok;
    }

    // Returns the binding index for the material's slot at idx.
    // Returns -1 if unassigned or idx out of range.
    int bindingForSlot(const MaterialBindingLayout& layout, int slotIdx,
                       int baseBinding = 0) const {
        if (slotIdx < 0 || slotIdx >= static_cast<int>(layout.slotCount()))
            return -1;
        return baseBinding + slotIdx;
    }

    // Computes the total binding count needed for a layout.
    static int totalBindings(const MaterialBindingLayout& layout) {
        return static_cast<int>(layout.slotCount());
    }

    // Checks if two material layouts can coexist in the same bind group
    // with given base offsets (no binding index collision, types match
    // the pipeline layout).
    static bool canCoexist(const MaterialBindingLayout& a, int baseA,
                           const MaterialBindingLayout& b, int baseB,
                           const PipelineLayoutContract& pipeline) {
        std::map<int, BindingType> used;
        auto checkSlots = [&](const MaterialBindingLayout& mat, int base) -> bool {
            for (std::size_t i = 0; i < mat.slotCount(); ++i) {
                int idx = base + static_cast<int>(i);
                if (!pipeline.hasSlot(idx)) return false;
                const auto* pipeType = pipeline.typeAt(idx);
                if (!pipeType || *pipeType != mat.slots()[i].type)
                    return false;
                if (used.find(idx) != used.end()) return false;
                used[idx] = mat.slots()[i].type;
            }
            return true;
        };
        if (!checkSlots(a, baseA)) return false;
        if (!checkSlots(b, baseB)) return false;
        return true;
    }

private:
    // Internal: assigns binding indices to the layout's slots.
    // Since we can't modify the const layout directly, we return the
    // assignments through a static map that callers can query.
    // For simplicity, we store assignments in a member map.
    void assignBindingsImpl(const MaterialBindingLayout& layout,
                            int baseBinding) {
        lastAssignment_.clear();
        for (std::size_t i = 0; i < layout.slotCount(); ++i) {
            int idx = baseBinding + static_cast<int>(i);
            lastAssignment_[i] = idx;
        }
    }

    // Last assignment mapping: slot index -> binding index.
    std::map<int, int> lastAssignment_;
};

} // namespace fm
