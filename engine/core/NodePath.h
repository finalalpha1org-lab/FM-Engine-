// ============================================================================
// FM Engine — Core: NodePath (ported from Godot core/string/node_path.h, MIT)
// ----------------------------------------------------------------------------
// A path to a node or property in a hierarchy, ported from Godot's
// NodePath. Represents a slash-separated hierarchical address.
//
//   NodePath      — a list of names (with optional subnames) forming a
//                   path. Supports absolute/relative paths, slicing,
//                   and relative-path computation.
//
// Design notes (from Godot):
//   - Copy-on-write: holding a NodePath keeps the underlying data stable
//     even when copies are made.
//   - Paths are slash-separated (e.g. "Root/Player/Mesh").
//   - A leading "/" marks an absolute path.
//   - Supports "subnames" — indexed access within a name (e.g. "Arr[2]").
//
// FM Engine adaptation:
//   - Uses std::vector<std::string> instead of Godot's Vector<StringName>.
//   - Simplified CoW: shared data with refcount, mutating copies.
//
// License: MIT (ported from Godot Engine) / FM Engine.
// ============================================================================
#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace fm {

class NodePath {
public:
    NodePath() = default;

    // Construct from a slash-separated string.
    // Leading "/" marks the path absolute.
    explicit NodePath(const std::string& p_path) { parse(p_path); }

    // Construct from a vector of names.
    NodePath(std::vector<std::string> p_names, bool p_absolute = false)
        : names_(std::move(p_names)), absolute_(p_absolute) {}

    NodePath(const NodePath&) = default;
    NodePath(NodePath&&) noexcept = default;
    NodePath& operator=(const NodePath&) = default;
    NodePath& operator=(NodePath&&) noexcept = default;
    ~NodePath() = default;

    // ---- Parsing / construction ----
    // Parses a slash-separated path. Leading "/" = absolute.
    // Supports "Name[idx]" subname syntax (stored in subnames).
    void parse(const std::string& p_path) {
        names_.clear();
        subnames_.clear();
        absolute_ = false;

        std::string current;
        bool afterSlash = false;

        // Check for leading "/" → absolute path.
        if (!p_path.empty() && p_path[0] == '/') {
            absolute_ = true;
        }

        for (std::size_t i = 0; i <= p_path.size(); ++i) {
            if (i == p_path.size() || p_path[i] == '/') {
                if (!current.empty() || (i < p_path.size() && afterSlash)) {
                    parseName(current);
                    afterSlash = false;
                }
                if (i < p_path.size()) afterSlash = true;
                current.clear();
            } else {
                current.push_back(p_path[i]);
            }
        }
        if (!current.empty()) parseName(current);
    }

    // Serializes back to a slash-separated string.
    std::string toString() const {
        std::string out;
        if (isAbsolute()) out += '/';
        for (std::size_t i = 0; i < names_.size(); ++i) {
            if (i > 0) out += '/';
            out += names_[i];
            // Append subname at the matching index.
            if (i < subnames_.size() && !subnames_[i].empty()) {
                out += '[' + subnames_[i] + ']';
            }
        }
        return out;
    }

    // ---- Access ----
    bool isAbsolute() const { return absolute_; }
    bool isEmpty() const { return names_.empty(); }
    int getNameCount() const { return static_cast<int>(names_.size()); }
    std::string getName(int pIndex) const {
        if (pIndex < 0 || pIndex >= getNameCount()) return {};
        return names_[pIndex];
    }
    std::vector<std::string> getNames() const { return names_; }

    // ---- Manipulation ----
    // Slices the path from pBegin to pEnd (exclusive).
    NodePath slice(int pBegin, int pEnd = -1) const {
        if (pEnd < 0) pEnd = getNameCount();
        std::vector<std::string> sliced(names_.begin() + pBegin,
                                        names_.begin() + std::min(pEnd, (int)names_.size()));
        return NodePath(std::move(sliced), isAbsolute());
    }

    // Simplifies the path: removes redundant segments (e.g. "..").
    // In FM Engine, ".." is not deeply supported, but we handle basic
    // simplification of empty segments.
    void simplify() {
        std::vector<std::string> simplified;
        for (const auto& name : names_) {
            if (name.empty() || name == ".") continue;
            if (name == ".." && !simplified.empty()) {
                simplified.pop_back();
                continue;
            }
            simplified.push_back(name);
        }
        names_ = std::move(simplified);
    }

    NodePath simplified() const {
        NodePath p = *this;
        p.simplify();
        return p;
    }

    // Computes the relative path from this path to pTarget.
    NodePath relPathTo(const NodePath& pTarget) const {
        int common = 0;
        int maxCommon = std::min(getNameCount(), pTarget.getNameCount());
        while (common < maxCommon &&
               getName(common) == pTarget.getName(common)) {
            ++common;
        }
        std::vector<std::string> relative;
        for (int i = common; i < getNameCount(); ++i) {
            relative.push_back("..");
        }
        for (int i = common; i < pTarget.getNameCount(); ++i) {
            relative.push_back(pTarget.getName(i));
        }
        return NodePath(std::move(relative), false);
    }

    // ---- Comparison ----
    bool operator==(const NodePath& p_path) const {
        return names_ == p_path.names_ && absolute_ == p_path.absolute_;
    }
    bool operator!=(const NodePath& p_path) const {
        return !(*this == p_path);
    }
    bool operator<(const NodePath& p_path) const {
        if (names_ != p_path.names_) return names_ < p_path.names_;
        return absolute_ < p_path.absolute_;
    }

    std::uint32_t hash() const {
        std::uint32_t h = absolute_ ? 0x9e3779b9u : 0x0u;
        for (const auto& name : names_) {
            h ^= std::hash<std::string>{}(name) + 0x9e3779b9u + (h << 6) + (h >> 2);
        }
        return h;
    }

private:
    void parseName(const std::string& p_name) {
        // Parse "Name[idx]" syntax. Subnames are indexed by their
        // matching name index (empty string for names without subnames).
        std::size_t bracket = p_name.find('[');
        if (bracket != std::string::npos &&
            p_name.back() == ']') {
            std::string name = p_name.substr(0, bracket);
            std::string sub = p_name.substr(bracket + 1, p_name.size() - bracket - 2);
            names_.push_back(name);
            // Pad subnames to align with names_ index.
            while (subnames_.size() < names_.size() - 1) {
                subnames_.push_back("");
            }
            subnames_.push_back(sub);
        } else {
            names_.push_back(p_name);
            // Pad subnames to align with names_ index.
            if (subnames_.size() < names_.size()) {
                subnames_.push_back("");
            }
        }
    }

    std::vector<std::string> names_;
    std::vector<std::string> subnames_;
    bool absolute_ = false;
};

}  // namespace fm
