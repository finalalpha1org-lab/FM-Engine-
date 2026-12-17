// FM Flow test: nodes, wires, execution, cycles, serialization.
#include <scripting/Flow.h>
#include <scripting/Native.h>
#include <cstdio>
#include <cmath>
static int gPass=0,gFail=0;
#define CHECK(c,m) do{if(c)++gPass;else{++gFail;std::printf("FAIL:%s\n",m);}}while(0)

int main(){
    { // 1. Create graph with Add node, wire inputs, execute
        fm::FlowGraph graph;
        fm::FlowContext ctx;
        int a = graph.addNode(std::make_unique<fm::AddNode>());
        int b = graph.addNode(std::make_unique<fm::AddNode>());
        CHECK(graph.nodeCount()==2, "flow: two nodes");
        // Set input values directly (no wires) for a standalone Add
        graph.node(a)->inputs[0].floatValue = 5.0f;
        graph.node(a)->inputs[1].floatValue = 3.0f;
        fm::FlowExecutor exec;
        CHECK(exec.execute(graph, ctx), "flow: execute ok");
        CHECK(std::abs(graph.node(a)->outputs[0].floatValue - 8.0f) < 0.001f,
              "flow: Add computes 5+3=8");
    }
    { // 2. Wire two nodes: Add -> Add (chained)
        fm::FlowGraph graph;
        fm::FlowContext ctx;
        int a = graph.addNode(std::make_unique<fm::AddNode>());
        int b = graph.addNode(std::make_unique<fm::AddNode>());
        // a: 2+3=5, wire a.result -> b.a, b: 5+10=15
        graph.node(a)->inputs[0].floatValue = 2.0f;
        graph.node(a)->inputs[1].floatValue = 3.0f;
        graph.addWire(a, 0, b, 0); // a.result -> b.a
        graph.node(b)->inputs[1].floatValue = 10.0f;
        fm::FlowExecutor exec;
        CHECK(exec.execute(graph, ctx), "flow: chained execute ok");
        CHECK(std::abs(graph.node(a)->outputs[0].floatValue - 5.0f) < 0.001f,
              "flow: first Add = 5");
        CHECK(std::abs(graph.node(b)->outputs[0].floatValue - 15.0f) < 0.001f,
              "flow: second Add = 15 (5+10)");
    }
    { // 3. Cycle detection
        fm::FlowGraph graph;
        fm::FlowContext ctx;
        int a = graph.addNode(std::make_unique<fm::AddNode>());
        int b = graph.addNode(std::make_unique<fm::AddNode>());
        graph.addWire(a, 0, b, 0); // a -> b
        graph.addWire(b, 0, a, 0); // b -> a (cycle!)
        fm::FlowExecutor exec;
        CHECK(exec.hasCycle(graph), "flow: cycle detected");
        CHECK(!exec.execute(graph, ctx), "flow: cycle blocks execution");
    }
    { // 4. Multiply node
        fm::FlowGraph graph;
        fm::FlowContext ctx;
        int m = graph.addNode(std::make_unique<fm::MultiplyNode>());
        graph.node(m)->inputs[0].floatValue = 4.0f;
        graph.node(m)->inputs[1].floatValue = 5.0f;
        fm::FlowExecutor exec;
        CHECK(exec.execute(graph, ctx), "flow: multiply execute");
        CHECK(std::abs(graph.node(m)->outputs[0].floatValue - 20.0f) < 0.001f,
              "flow: 4*5=20");
    }
    { // 5. Serialization round-trip
        fm::FlowGraph graph;
        int a = graph.addNode(std::make_unique<fm::AddNode>());
        int b = graph.addNode(std::make_unique<fm::MultiplyNode>());
        graph.node(a)->inputs[0].floatValue = 1.0f;
        graph.node(a)->inputs[1].floatValue = 2.0f;
        graph.addWire(a, 0, b, 0);
        std::string json = graph.serialize();
        CHECK(!json.empty(), "flow: serialize non-empty");
        fm::FlowGraph graph2;
        CHECK(graph2.deserialize(json), "flow: deserialize ok");
        CHECK(graph2.nodeCount()==2, "flow: deserialized node count");
        CHECK(graph2.wireCount()==1, "flow: deserialized wire count");
        // Execute deserialized graph (set input values after deserialize —
        // only structure is serialized, not runtime values).
        graph2.node(0)->inputs[0].floatValue = 1.0f;
        graph2.node(0)->inputs[1].floatValue = 2.0f;
        fm::FlowContext ctx;
        fm::FlowExecutor exec;
        CHECK(exec.execute(graph2, ctx), "flow: deserialized execute");
        CHECK(std::abs(graph2.node(0)->outputs[0].floatValue - 3.0f) < 0.001f,
              "flow: deserialized Add = 3");
    }
    { // 6. SetPosition node with GameScene
        fm::GameScene scene;
        auto* obj = scene.createGameObject("test");
        fm::FlowGraph graph;
        fm::FlowContext ctx;
        ctx.scene = &scene;
        int sp = graph.addNode(std::make_unique<fm::SetPositionNode>());
        graph.node(sp)->inputs[0].stringValue = "test";
        graph.node(sp)->inputs[1].vec3Value = fm::Vec3(10, 20, 30);
        fm::FlowExecutor exec;
        CHECK(exec.execute(graph, ctx), "flow: SetPosition execute");
        CHECK(obj->position().x==10.0f && obj->position().y==20.0f && obj->position().z==30.0f,
              "flow: SetPosition moved object");
    }
    { // 7. Type mismatch wire rejected
        fm::FlowGraph graph;
        int a = graph.addNode(std::make_unique<fm::AddNode>());     // float output
        int sp = graph.addNode(std::make_unique<fm::SetPositionNode>()); // vec3 input
        int before = graph.wireCount();
        graph.addWire(a, 0, sp, 0); // float -> string (mismatch)
        CHECK(graph.wireCount()==before, "flow: type mismatch wire rejected");
    }
    { // 8. RemoveNode cleans up wires + fixes indices
        fm::FlowGraph graph;
        int a = graph.addNode(std::make_unique<fm::AddNode>());
        int b = graph.addNode(std::make_unique<fm::AddNode>());
        int c = graph.addNode(std::make_unique<fm::AddNode>());
        graph.addWire(a, 0, b, 0);
        graph.addWire(b, 0, c, 0);
        CHECK(graph.wireCount()==2, "flow: two wires before remove");
        graph.removeNode(b); // remove middle
        CHECK(graph.nodeCount()==2, "flow: node removed");
        CHECK(graph.wireCount()==0, "flow: wires touching removed node cleaned");
        // a should now be index 0, c should be index 1
        CHECK(graph.node(0)->type=="Add", "flow: first node intact");
        CHECK(graph.node(1)->type=="Add", "flow: second node intact");
    }
    { // 9. CreateObject node
        fm::GameScene scene;
        fm::FlowGraph graph;
        fm::FlowContext ctx;
        ctx.scene = &scene;
        int co = graph.addNode(std::make_unique<fm::CreateObjectNode>());
        graph.node(co)->inputs[0].stringValue = "created";
        fm::FlowExecutor exec;
        CHECK(exec.execute(graph, ctx), "flow: CreateObject execute");
        CHECK(scene.getNode("created")!=nullptr, "flow: object created via graph");
        CHECK(graph.node(co)->outputs[0].stringValue=="created", "flow: output propagated");
    }
    std::printf("\n%d passed, %d failed\n", gPass, gFail);
    return gFail==0?0:1;
}
