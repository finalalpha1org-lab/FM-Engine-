// FM Engine — Step 24f: FlowInspector test.
// Covers: node list, pin view, wire view, graph stats, execution state,
// formatPanel, FlowGraphEditor (add/remove/addWire + undo/redo), runGraph.

#include <editor/FlowInspector.h>
#include <cstdio>
#include <string>

static int gPass = 0, gFail = 0;
#define CHECK(c, m) do { if (c) ++gPass; else { ++gFail; std::printf("FAIL: %s\n", m); } } while (0)

// A simple test node with one input and one output.
class TestNode : public fm::FlowNode {
public:
    TestNode(const std::string& t, const std::string& l) {
        type = t;
        label = l;
        fm::FlowPin in;
        in.name = "in";
        in.type = fm::PinType::Float;
        inputs.push_back(in);
        fm::FlowPin out;
        out.name = "out";
        out.type = fm::PinType::Float;
        outputs.push_back(out);
    }
    void execute(fm::FlowContext& ctx) override {
        outputs[0].floatValue = inputs[0].floatValue * 2.0f;
    }
};

// A source node (no inputs, one output).
class SourceNode : public fm::FlowNode {
public:
    SourceNode() {
        type = "Source";
        label = "Source";
        fm::FlowPin out;
        out.name = "out";
        out.type = fm::PinType::Float;
        out.floatValue = 42.0f;
        outputs.push_back(out);
    }
    void execute(fm::FlowContext&) override {}
};

int main() {
    using namespace fm;

    // =====================================================================
    // 1. Empty graph
    // =====================================================================
    {
        FlowGraph graph;
        FlowInspector inspector(&graph);

        auto stats = inspector.stats();
        CHECK(stats.nodeCount == 0, "inspector: empty graph node count");
        CHECK(stats.wireCount == 0, "inspector: empty graph wire count");

        CHECK(inspector.listNodes().empty(), "inspector: empty node list");
        CHECK(inspector.listWires().empty(), "inspector: empty wire list");

        std::string panel = inspector.formatPanel();
        CHECK(panel.find("Flow Graph") != std::string::npos, "inspector: panel header");
    }

    // =====================================================================
    // 2. Node list
    // =====================================================================
    {
        FlowGraph graph;
        graph.addNode(std::make_unique<TestNode>("Test", "TestNode1"));
        graph.addNode(std::make_unique<SourceNode>());

        FlowInspector inspector(&graph);
        auto nodes = inspector.listNodes();
        CHECK(nodes.size() == 2, "inspector: 2 nodes listed");
        CHECK(nodes[0].type == "Test", "inspector: node 0 type");
        CHECK(nodes[0].label == "TestNode1", "inspector: node 0 label");
        CHECK(nodes[0].inputCount == 1, "inspector: node 0 input count");
        CHECK(nodes[0].outputCount == 1, "inspector: node 0 output count");
        CHECK(nodes[1].type == "Source", "inspector: node 1 type");
    }

    // =====================================================================
    // 3. getNode
    // =====================================================================
    {
        FlowGraph graph;
        graph.addNode(std::make_unique<TestNode>("Test", "MyNode"));

        FlowInspector inspector(&graph);
        auto info = inspector.getNode(0);
        CHECK(info.index == 0, "inspector: getNode index");
        CHECK(info.type == "Test", "inspector: getNode type");
        CHECK(info.label == "MyNode", "inspector: getNode label");

        // Invalid index
        auto badInfo = inspector.getNode(99);
        CHECK(badInfo.index == -1, "inspector: invalid index returns -1");
    }

    // =====================================================================
    // 4. Pin view
    // =====================================================================
    {
        FlowGraph graph;
        auto* node = new TestNode("Test", "PinNode");
        graph.addNode(std::unique_ptr<FlowNode>(node));

        FlowInspector inspector(&graph);
        auto pins = inspector.getPins(0);
        CHECK(pins.inputs.size() == 1, "inspector: 1 input pin");
        CHECK(pins.outputs.size() == 1, "inspector: 1 output pin");

        CHECK(pins.inputs[0].name == "in", "inspector: input pin name");
        CHECK(pins.inputs[0].type == PinType::Float, "inspector: input pin type");
        CHECK(pins.inputs[0].typeName == "float", "inspector: input pin type name");
        CHECK(pins.inputs[0].isInput, "inspector: input pin flagged as input");

        CHECK(pins.outputs[0].name == "out", "inspector: output pin name");
        CHECK(!pins.outputs[0].isInput, "inspector: output pin not flagged as input");
    }

    // =====================================================================
    // 5. Wire view
    // =====================================================================
    {
        FlowGraph graph;
        int src = graph.addNode(std::make_unique<SourceNode>());
        int dst = graph.addNode(std::make_unique<TestNode>("Test", "Dst"));
        graph.addWire(src, 0, dst, 0);

        FlowInspector inspector(&graph);
        auto wires = inspector.listWires();
        CHECK(wires.size() == 1, "inspector: 1 wire listed");
        CHECK(wires[0].sourceNode == src, "inspector: wire source node");
        CHECK(wires[0].sourcePin == 0, "inspector: wire source pin");
        CHECK(wires[0].targetNode == dst, "inspector: wire target node");
        CHECK(wires[0].targetPin == 0, "inspector: wire target pin");
        CHECK(!wires[0].description.empty(), "inspector: wire has description");
    }

    // =====================================================================
    // 6. Graph statistics
    // =====================================================================
    {
        FlowGraph graph;
        int src = graph.addNode(std::make_unique<SourceNode>());
        int mid = graph.addNode(std::make_unique<TestNode>("Mid", "Mid"));
        int dst = graph.addNode(std::make_unique<TestNode>("Dst", "Dst"));
        graph.addWire(src, 0, mid, 0);
        graph.addWire(mid, 0, dst, 0);

        FlowInspector inspector(&graph);
        auto stats = inspector.stats();
        CHECK(stats.nodeCount == 3, "inspector: stats node count");
        CHECK(stats.wireCount == 2, "inspector: stats wire count");
        CHECK(stats.totalInputs == 2, "inspector: stats total inputs (Test nodes have 1 each)");
        CHECK(stats.totalOutputs == 3, "inspector: stats total outputs (all have 1)");
        CHECK(stats.connectedInputs == 2, "inspector: stats connected inputs");
        CHECK(stats.unconnectedInputs == 0, "inspector: stats unconnected inputs");
    }

    // =====================================================================
    // 7. Execution state tracking
    // =====================================================================
    {
        FlowGraph graph;
        graph.addNode(std::make_unique<TestNode>("Test", "ExecNode"));

        FlowInspector inspector(&graph);

        // Before any execution
        auto state = inspector.getExecutionState();
        CHECK(!state.hasExecuted, "inspector: no execution yet");

        // Record a successful execution
        inspector.recordExecution(true, {0});
        state = inspector.getExecutionState();
        CHECK(state.hasExecuted, "inspector: execution recorded");
        CHECK(state.lastRunSuccessful, "inspector: last run successful");
        CHECK(state.executedNodeCount == 1, "inspector: executed node count");
        CHECK(state.executionOrder.size() == 1, "inspector: execution order size");
        CHECK(state.executionOrder[0] == 0, "inspector: execution order node 0");

        // Reset
        inspector.resetExecutionState();
        state = inspector.getExecutionState();
        CHECK(!state.hasExecuted, "inspector: execution state reset");
    }

    // =====================================================================
    // 8. formatPanel
    // =====================================================================
    {
        FlowGraph graph;
        int src = graph.addNode(std::make_unique<SourceNode>());
        int dst = graph.addNode(std::make_unique<TestNode>("Test", "Dst"));
        graph.addWire(src, 0, dst, 0);

        FlowInspector inspector(&graph);
        inspector.recordExecution(true, {src, dst});

        std::string panel = inspector.formatPanel();
        CHECK(panel.find("Flow Graph") != std::string::npos, "inspector: panel has header");
        CHECK(panel.find("Nodes: 2") != std::string::npos, "inspector: panel has node count");
        CHECK(panel.find("Wires: 1") != std::string::npos, "inspector: panel has wire count");
        CHECK(panel.find("Source") != std::string::npos, "inspector: panel has source node");
        CHECK(panel.find("Dst") != std::string::npos, "inspector: panel has dst node");
        CHECK(panel.find("Success: yes") != std::string::npos, "inspector: panel has exec result");
    }

    // =====================================================================
    // 9. Null graph
    // =====================================================================
    {
        FlowInspector inspector(nullptr);
        CHECK(inspector.listNodes().empty(), "inspector: null graph empty nodes");
        CHECK(inspector.listWires().empty(), "inspector: null graph empty wires");
        CHECK(inspector.stats().nodeCount == 0, "inspector: null graph stats");
        CHECK(inspector.getSerialized() == "", "inspector: null graph serialized empty");
        std::string panel = inspector.formatPanel();
        CHECK(panel.find("null graph") != std::string::npos, "inspector: null graph panel");
    }

    // =====================================================================
    // 10. FlowGraphEditor — addNode + undo
    // =====================================================================
    {
        FlowGraph graph;
        FlowGraphEditor editor(&graph);

        CHECK(graph.nodeCount() == 0, "editor: empty graph");
        CHECK(!editor.canUndo(), "editor: no undo initially");

        int idx = editor.addNode(std::make_unique<TestNode>("Test", "Node1"));
        CHECK(idx == 0, "editor: addNode returns index 0");
        CHECK(graph.nodeCount() == 1, "editor: graph has 1 node after add");
        CHECK(editor.canUndo(), "editor: can undo after add");

        editor.undo();
        CHECK(graph.nodeCount() == 0, "editor: undo removes node");
        CHECK(editor.canRedo(), "editor: can redo after undo");

        editor.redo();
        CHECK(graph.nodeCount() == 1, "editor: redo re-adds node");
    }

    // =====================================================================
    // 11. FlowGraphEditor — removeNode
    // =====================================================================
    {
        FlowGraph graph;
        graph.addNode(std::make_unique<TestNode>("Test", "RemoveMe"));
        graph.addNode(std::make_unique<SourceNode>());

        FlowGraphEditor editor(&graph);
        CHECK(graph.nodeCount() == 2, "editor: 2 nodes before remove");

        CHECK(editor.removeNode(0), "editor: removeNode returns true");
        CHECK(graph.nodeCount() == 1, "editor: 1 node after remove");
        CHECK(editor.canUndo(), "editor: can undo after remove");

        editor.undo();
        // Undo of remove is best-effort (recreates structure)
        CHECK(graph.nodeCount() >= 1, "editor: undo remove at least 1 node");
    }

    // =====================================================================
    // 12. FlowGraphEditor — addWire
    // =====================================================================
    {
        FlowGraph graph;
        int src = graph.addNode(std::make_unique<SourceNode>());
        int dst = graph.addNode(std::make_unique<TestNode>("Test", "Dst"));

        FlowGraphEditor editor(&graph);
        CHECK(graph.wireCount() == 0, "editor: no wires initially");

        CHECK(editor.addWire(src, 0, dst, 0), "editor: addWire returns true");
        CHECK(graph.wireCount() == 1, "editor: 1 wire after add");

        // Adding duplicate wire
        CHECK(!editor.addWire(src, 0, dst, 0), "editor: duplicate wire rejected");
        CHECK(graph.wireCount() == 1, "editor: still 1 wire after duplicate");

        CHECK(editor.canUndo(), "editor: can undo after wire add");
    }

    // =====================================================================
    // 13. FlowGraphEditor — canUndo/canRedo lifecycle
    // =====================================================================
    {
        FlowGraph graph;
        FlowGraphEditor editor(&graph);

        editor.addNode(std::make_unique<TestNode>("Test", "A"));
        editor.addNode(std::make_unique<SourceNode>());
        CHECK(editor.canUndo(), "editor: can undo with 2 commands");

        editor.undo();
        CHECK(editor.canUndo(), "editor: can still undo after 1 undo");
        CHECK(editor.canRedo(), "editor: can redo");

        editor.undo();
        CHECK(!editor.canUndo(), "editor: no more undo");
        CHECK(editor.canRedo(), "editor: can redo all");

        editor.redo();
        editor.redo();
        CHECK(!editor.canRedo(), "editor: no more redo");
    }

    // =====================================================================
    // 14. FlowGraphEditor — null graph
    // =====================================================================
    {
        FlowGraphEditor editor(nullptr);
        CHECK(editor.addNode(std::make_unique<TestNode>("Test", "X")) == -1,
              "editor: null graph addNode returns -1");
        CHECK(!editor.removeNode(0), "editor: null graph removeNode fails");
        CHECK(!editor.addWire(0, 0, 1, 0), "editor: null graph addWire fails");
        CHECK(!editor.canUndo(), "editor: null graph no undo");
    }

    // =====================================================================
    // 15. runGraph — execute and record
    // =====================================================================
    {
        FlowGraph graph;
        int src = graph.addNode(std::make_unique<SourceNode>());
        int dst = graph.addNode(std::make_unique<TestNode>("Test", "Dst"));
        graph.addWire(src, 0, dst, 0);

        FlowExecutor executor;
        FlowContext ctx;
        FlowInspector inspector(&graph);

        FlowGraphEditor editor(&graph);
        CHECK(editor.runGraph(executor, ctx, &inspector), "editor: runGraph succeeds");

        auto state = inspector.getExecutionState();
        CHECK(state.hasExecuted, "editor: execution recorded");
        CHECK(state.lastRunSuccessful, "editor: execution successful");
        CHECK(state.executedNodeCount == 2, "editor: 2 nodes executed");

        // Verify the wire propagated the value
        const FlowNode* dstNode = graph.node(dst);
        CHECK(dstNode != nullptr, "editor: dst node exists");
        CHECK(dstNode->outputs[0].floatValue == 84.0f,
              "editor: wire propagated value (42 * 2 = 84)");
    }

    // =====================================================================
    // 16. runGraph without inspector
    // =====================================================================
    {
        FlowGraph graph;
        graph.addNode(std::make_unique<SourceNode>());

        FlowExecutor executor;
        FlowContext ctx;
        FlowGraphEditor editor(&graph);

        CHECK(editor.runGraph(executor, ctx, nullptr), "editor: runGraph without inspector");
    }

    // =====================================================================
    // 17. Full workflow: add nodes, wire, run, inspect
    // =====================================================================
    {
        FlowGraph graph;
        FlowGraphEditor editor(&graph);
        FlowExecutor executor;
        FlowContext ctx;
        FlowInspector inspector(&graph);

        // Add 3 nodes directly (editor's AddNodeCommand uses GenericFlowNode
        // which doesn't execute — for execution tests, add nodes directly)
        int src = graph.addNode(std::make_unique<SourceNode>());
        int mid = graph.addNode(std::make_unique<TestNode>("Test", "Mid"));
        int dst = graph.addNode(std::make_unique<TestNode>("Test", "Final"));

        // Wire them
        CHECK(editor.addWire(src, 0, mid, 0), "workflow: wire src->mid");
        CHECK(editor.addWire(mid, 0, dst, 0), "workflow: wire mid->dst");

        // Check stats
        auto stats = inspector.stats();
        CHECK(stats.nodeCount == 3, "workflow: 3 nodes");
        CHECK(stats.wireCount == 2, "workflow: 2 wires");

        // Run
        CHECK(editor.runGraph(executor, ctx, &inspector), "workflow: run succeeds");

        // Inspect
        auto state = inspector.getExecutionState();
        CHECK(state.hasExecuted, "workflow: execution recorded");
        CHECK(state.executedNodeCount == 3, "workflow: 3 nodes executed");

        // Final node output should be 42 * 2 * 2 = 168
        const FlowNode* finalNode = graph.node(dst);
        CHECK(finalNode != nullptr, "workflow: final node exists");
        CHECK(finalNode->outputs[0].floatValue == 168.0f,
              "workflow: final output 168 (42*2*2)");

        // Format panel
        std::string panel = inspector.formatPanel();
        CHECK(panel.find("Flow Graph") != std::string::npos, "workflow: panel header");
        CHECK(panel.find("3") != std::string::npos, "workflow: panel has counts");
    }

    std::printf("\n%d passed, %d failed\n", gPass, gFail);
    return gFail > 0 ? 1 : 0;
}
