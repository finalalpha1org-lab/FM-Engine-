// fm_doctool — FM Engine's equivalent of `godot --doctool` + make_rst.py +
// doc_status.py in one small command.
//
//   fm_doctool [--xml DIR] [--md DIR] [--status] [--check]
//
//   --xml DIR   regenerate the class XML in DIR (default docs/classes):
//               the skeleton comes from reflection (FM Flow node types,
//               FM Script natives), the prose already in DIR is kept.
//   --md DIR    render Markdown pages + index.md into DIR (default docs/api)
//   --status    print the documentation coverage table (doc_status.py)
//   --check     exit 1 on cross-reference errors or malformed XML (CI mode,
//               like make_rst.py's non-zero exit)
//
// Build:  g++ -std=c++17 -I . -I engine -I shared ... tools/fm_doctool.cpp
#include <core/DocData.h>
#include <editor/DocGenerator.h>
#include <editor/DocMarkdown.h>
#include <scripting/Flow.h>
#include <scripting/ScriptInterpreter.h>

#include <cstdio>
#include <cstring>
#include <string>

using namespace fm;

int main(int argc, char** argv) {
    std::string xmlDir = "docs/classes", mdDir = "docs/api";
    bool doXml = false, doMd = false, status = false, check = false;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        auto next = [&](std::string& dst) {
            if (i + 1 < argc && argv[i + 1][0] != '-') dst = argv[++i];
        };
        if (a == "--xml") { doXml = true; next(xmlDir); }
        else if (a == "--md") { doMd = true; next(mdDir); }
        else if (a == "--status") status = true;
        else if (a == "--check") check = true;
        else {
            std::printf("usage: fm_doctool [--xml DIR] [--md DIR] [--status] [--check]\n");
            return a == "--help" || a == "-h" ? 0 : 2;
        }
    }
    if (!doXml && !doMd && !status && !check) doXml = doMd = status = true;

    // 1. Skeleton from reflection.
    DocTools generated;
    docgen::addFlowNodes(
        generated, flowNodeTypeNames(), [](const std::string& t) { return createFlowNode(t); },
        [](const FlowPin& p) { return std::string(pinTypeName(p.type)); },
        [](const FlowPin& p) {
            return (p.type == PinType::Exec || p.type == PinType::None) ? std::string() : flowPinToString(p);
        });
    ScriptInterpreter interp;
    docgen::addNatives(generated, interp.nativeNames());

    // 2. Merge with the prose on disk (or just load it for --md/--status).
    DocTools docs;
    std::string err;
    if (doXml) {
        int n = docgen::regenerate(generated, xmlDir, &err);
        if (n < 0) {
            std::fprintf(stderr, "fm_doctool: %s\n", err.c_str());
            return 1;
        }
        std::printf("Wrote %d class files to %s\n", n, xmlDir.c_str());
        docs = generated;
    } else {
        if (docs.loadClasses(xmlDir, &err) < 0) {
            std::fprintf(stderr, "fm_doctool: %s\n", err.c_str());
            return 1;
        }
    }

    // 3. Render + validate.
    std::vector<std::string> errors;
    if (doMd) {
        errors = docgen::renderMarkdown(docs, mdDir);
        std::printf("Rendered %zu pages to %s\n", docs.classes.size(), mdDir.c_str());
    } else if (check) {
        DocMarkdown md(docs);
        for (const auto& [n, c] : docs.classes) md.classPage(c);
        errors = md.errors();
    }
    for (const auto& e : errors) std::fprintf(stderr, "ERROR: %s\n", e.c_str());

    if (status) std::printf("\n%s", DocStatusReport::build(docs).table().c_str());
    if (check && !errors.empty()) {
        std::fprintf(stderr, "%zu documentation error(s).\n", errors.size());
        return 1;
    }
    return 0;
}
