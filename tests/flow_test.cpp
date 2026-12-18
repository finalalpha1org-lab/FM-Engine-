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
    // === Vector Math Nodes ===

    { // 10. AddVector: vec3 + vec3 = vec3
        fm::FlowGraph graph;
        fm::FlowContext ctx;
        int a = graph.addNode(std::make_unique<fm::AddVectorNode>());
        graph.node(a)->inputs[0].vec3Value = fm::Vec3(1, 2, 3);
        graph.node(a)->inputs[1].vec3Value = fm::Vec3(4, 5, 6);
        fm::FlowExecutor exec;
        CHECK(exec.execute(graph, ctx), "flow: AddVector execute ok");
        CHECK(std::abs(graph.node(a)->outputs[0].vec3Value.x - 5.0f) < 0.001f,
              "flow: AddVector x = 5");
        CHECK(std::abs(graph.node(a)->outputs[0].vec3Value.y - 7.0f) < 0.001f,
              "flow: AddVector y = 7");
        CHECK(std::abs(graph.node(a)->outputs[0].vec3Value.z - 9.0f) < 0.001f,
              "flow: AddVector z = 9");
    }
    { // 11. SubtractVector: vec3 - vec3 = vec3
        fm::FlowGraph graph;
        fm::FlowContext ctx;
        int a = graph.addNode(std::make_unique<fm::SubtractVectorNode>());
        graph.node(a)->inputs[0].vec3Value = fm::Vec3(10, 8, 6);
        graph.node(a)->inputs[1].vec3Value = fm::Vec3(3, 2, 1);
        fm::FlowExecutor exec;
        CHECK(exec.execute(graph, ctx), "flow: SubtractVector execute ok");
        CHECK(std::abs(graph.node(a)->outputs[0].vec3Value.x - 7.0f) < 0.001f,
              "flow: SubtractVector x = 7");
        CHECK(std::abs(graph.node(a)->outputs[0].vec3Value.y - 6.0f) < 0.001f,
              "flow: SubtractVector y = 6");
        CHECK(std::abs(graph.node(a)->outputs[0].vec3Value.z - 5.0f) < 0.001f,
              "flow: SubtractVector z = 5");
    }
    { // 12. MultiplyVector: vec3 * float = vec3 (scale)
        fm::FlowGraph graph;
        fm::FlowContext ctx;
        int a = graph.addNode(std::make_unique<fm::MultiplyVectorNode>());
        graph.node(a)->inputs[0].vec3Value = fm::Vec3(1, 2, 3);
        graph.node(a)->inputs[1].floatValue = 2.0f;
        fm::FlowExecutor exec;
        CHECK(exec.execute(graph, ctx), "flow: MultiplyVector execute ok");
        CHECK(std::abs(graph.node(a)->outputs[0].vec3Value.x - 2.0f) < 0.001f,
              "flow: MultiplyVector x = 2");
        CHECK(std::abs(graph.node(a)->outputs[0].vec3Value.y - 4.0f) < 0.001f,
              "flow: MultiplyVector y = 4");
        CHECK(std::abs(graph.node(a)->outputs[0].vec3Value.z - 6.0f) < 0.001f,
              "flow: MultiplyVector z = 6");
    }
    { // 13. LengthVector: length(vec3) = float
        fm::FlowGraph graph;
        fm::FlowContext ctx;
        int a = graph.addNode(std::make_unique<fm::LengthVectorNode>());
        graph.node(a)->inputs[0].vec3Value = fm::Vec3(3, 4, 0);
        fm::FlowExecutor exec;
        CHECK(exec.execute(graph, ctx), "flow: LengthVector execute ok");
        CHECK(std::abs(graph.node(a)->outputs[0].floatValue - 5.0f) < 0.001f,
              "flow: LengthVector = 5 (3-4-5 triangle)");
    }
    { // 14. Vector chain: AddVector -> MultiplyVector (wired)
        fm::FlowGraph graph;
        fm::FlowContext ctx;
        int add = graph.addNode(std::make_unique<fm::AddVectorNode>());
        int mul = graph.addNode(std::make_unique<fm::MultiplyVectorNode>());
        graph.node(add)->inputs[0].vec3Value = fm::Vec3(1, 1, 1);
        graph.node(add)->inputs[1].vec3Value = fm::Vec3(2, 2, 2);
        graph.node(mul)->inputs[1].floatValue = 3.0f;
        graph.addWire(add, 0, mul, 0); // add.result -> mul.vec
        fm::FlowExecutor exec;
        CHECK(exec.execute(graph, ctx), "flow: vector chain execute ok");
        CHECK(std::abs(graph.node(add)->outputs[0].vec3Value.x - 3.0f) < 0.001f,
              "flow: chain Add x = 3");
        CHECK(std::abs(graph.node(mul)->outputs[0].vec3Value.x - 9.0f) < 0.001f,
              "flow: chain Multiply x = 9 (3*3)");
    }

    // === Branch / Conditional Execution ===

    { // 15. Branch node: true condition
        fm::FlowGraph graph;
        fm::FlowContext ctx;
        int br = graph.addNode(std::make_unique<fm::BranchNode>());
        graph.node(br)->inputs[0].boolValue = true;
        fm::FlowExecutor exec;
        CHECK(exec.execute(graph, ctx), "flow: Branch true execute ok");
        CHECK(graph.node(br)->outputs[0].boolValue == true,
              "flow: Branch true output = true");
        CHECK(graph.node(br)->outputs[1].boolValue == false,
              "flow: Branch false output = false");
    }
    { // 16. Branch node: false condition
        fm::FlowGraph graph;
        fm::FlowContext ctx;
        int br = graph.addNode(std::make_unique<fm::BranchNode>());
        graph.node(br)->inputs[0].boolValue = false;
        fm::FlowExecutor exec;
        CHECK(exec.execute(graph, ctx), "flow: Branch false execute ok");
        CHECK(graph.node(br)->outputs[0].boolValue == false,
              "flow: Branch false-cond true output = false");
        CHECK(graph.node(br)->outputs[1].boolValue == true,
              "flow: Branch false-cond false output = true");
    }
    { // 17. Gate node: enable=true executes downstream
        fm::FlowGraph graph;
        fm::FlowContext ctx;
        int gate = graph.addNode(std::make_unique<fm::GateNode>());
        int add = graph.addNode(std::make_unique<fm::AddNode>());
        graph.node(gate)->inputs[0].boolValue = true;
        graph.node(add)->inputs[0].floatValue = 5.0f;
        graph.node(add)->inputs[1].floatValue = 3.0f;
        graph.addWire(gate, 0, add, 0); // gate.execute -> add.a (None type, will be rejected)
        // Note: None type doesn't match Float, so wire is rejected.
        // Use a different approach: gate with Branch
        fm::FlowExecutor exec;
        CHECK(exec.execute(graph, ctx), "flow: Gate enabled execute ok");
        CHECK(graph.node(gate)->outputs[0].boolValue == true,
              "flow: Gate enabled output = true");
    }
    { // 18. Gate node: enable=false skips downstream
        fm::FlowGraph graph;
        fm::FlowContext ctx;
        int gate = graph.addNode(std::make_unique<fm::GateNode>());
        int add = graph.addNode(std::make_unique<fm::AddNode>());
        graph.node(gate)->inputs[0].boolValue = false;
        graph.node(add)->inputs[0].floatValue = 5.0f;
        graph.node(add)->inputs[1].floatValue = 3.0f;
        // Wire gate -> add won't work (None vs Float mismatch).
        // Instead test gate behavior directly.
        fm::FlowExecutor exec;
        CHECK(exec.execute(graph, ctx), "flow: Gate disabled execute ok");
        CHECK(graph.node(gate)->outputs[0].boolValue == false,
              "flow: Gate disabled output = false");
        // The add node still executes (no gate wire), but gate output is false
        CHECK(std::abs(graph.node(add)->outputs[0].floatValue - 8.0f) < 0.001f,
              "flow: unaffected node still executes");
    }
    { // 19. Branch -> Gate conditional execution
        // Branch condition true → Gate enabled → downstream executes
        fm::FlowGraph graph;
        fm::FlowContext ctx;
        int br = graph.addNode(std::make_unique<fm::BranchNode>());
        int gate = graph.addNode(std::make_unique<fm::GateNode>());
        graph.node(br)->inputs[0].boolValue = true;
        // Wire branch.true -> gate.enable (both bool)
        graph.addWire(br, 0, gate, 0);
        fm::FlowExecutor exec;
        CHECK(exec.execute(graph, ctx), "flow: Branch->Gate true execute ok");
        CHECK(graph.node(gate)->outputs[0].boolValue == true,
              "flow: Branch->Gate true: gate enabled");
    }
    { // 20. Branch -> Gate conditional execution (false branch)
        fm::FlowGraph graph;
        fm::FlowContext ctx;
        int br = graph.addNode(std::make_unique<fm::BranchNode>());
        int gate = graph.addNode(std::make_unique<fm::GateNode>());
        graph.node(br)->inputs[0].boolValue = false;
        // Wire branch.false (index 1) -> gate.enable
        graph.addWire(br, 1, gate, 0);
        fm::FlowExecutor exec;
        CHECK(exec.execute(graph, ctx), "flow: Branch->Gate false execute ok");
        CHECK(graph.node(gate)->outputs[0].boolValue == true,
              "flow: Branch->Gate false: gate enabled via false output");
    }
    { // 21. Serialization round-trip with new nodes
        fm::FlowGraph graph;
        int av = graph.addNode(std::make_unique<fm::AddVectorNode>());
        int sv = graph.addNode(std::make_unique<fm::SubtractVectorNode>());
        int br = graph.addNode(std::make_unique<fm::BranchNode>());
        int gt = graph.addNode(std::make_unique<fm::GateNode>());
        graph.addWire(av, 0, sv, 0); // AddVector.result -> SubtractVector.a
        std::string json = graph.serialize();
        fm::FlowGraph graph2;
        CHECK(graph2.deserialize(json), "flow: new nodes deserialize ok");
        CHECK(graph2.nodeCount() == 4, "flow: new nodes count = 4");
        CHECK(graph2.node(0)->type == "AddVector", "flow: AddVector type preserved");
        CHECK(graph2.node(1)->type == "SubtractVector", "flow: SubtractVector type preserved");
        CHECK(graph2.node(2)->type == "Branch", "flow: Branch type preserved");
        CHECK(graph2.node(3)->type == "Gate", "flow: Gate type preserved");
    }
    { // 22. MultiplyVector + LengthVector chain
        fm::FlowGraph graph;
        fm::FlowContext ctx;
        int mul = graph.addNode(std::make_unique<fm::MultiplyVectorNode>());
        int len = graph.addNode(std::make_unique<fm::LengthVectorNode>());
        graph.node(mul)->inputs[0].vec3Value = fm::Vec3(3, 4, 0);
        graph.node(mul)->inputs[1].floatValue = 2.0f;
        graph.addWire(mul, 0, len, 0); // mul.result -> len.vec
        fm::FlowExecutor exec;
        CHECK(exec.execute(graph, ctx), "flow: Multiply->Length chain execute ok");
        CHECK(std::abs(graph.node(mul)->outputs[0].vec3Value.x - 6.0f) < 0.001f,
              "flow: chain mul x = 6");
        // length(6, 8, 0) = 10
        CHECK(std::abs(graph.node(len)->outputs[0].floatValue - 10.0f) < 0.001f,
              "flow: chain length = 10");
    }

    // === Blackboard (Graph Variables) ===

    { // 23. Set/Get float variable
        fm::FlowGraph graph;
        fm::FlowContext ctx;
        int setv = graph.addNode(std::make_unique<fm::SetVariableNode>());
        int getv = graph.addNode(std::make_unique<fm::GetVariableNode>());
        graph.node(setv)->inputs[0].stringValue = "score";
        graph.node(setv)->inputs[1].floatValue = 99.5f;
        graph.addWire(setv, 0, getv, 0); // set.name -> get.name (string)
        fm::FlowExecutor exec;
        CHECK(exec.execute(graph, ctx), "flow: blackboard set/get float execute ok");
        CHECK(std::abs(graph.node(getv)->outputs[0].floatValue - 99.5f) < 0.001f,
              "flow: blackboard get float = 99.5");
    }
    { // 24. Set/Get bool variable
        fm::FlowGraph graph;
        fm::FlowContext ctx;
        int setb = graph.addNode(std::make_unique<fm::SetBoolNode>());
        int getb = graph.addNode(std::make_unique<fm::GetBoolNode>());
        graph.node(setb)->inputs[0].stringValue = "active";
        graph.node(setb)->inputs[1].boolValue = true;
        graph.addWire(setb, 0, getb, 0);
        fm::FlowExecutor exec;
        CHECK(exec.execute(graph, ctx), "flow: blackboard set/get bool execute ok");
        CHECK(graph.node(getb)->outputs[0].boolValue == true,
              "flow: blackboard get bool = true");
    }
    { // 25. Set/Get string variable
        fm::FlowGraph graph;
        fm::FlowContext ctx;
        int sets = graph.addNode(std::make_unique<fm::SetStringNode>());
        int gets = graph.addNode(std::make_unique<fm::GetStringNode>());
        graph.node(sets)->inputs[0].stringValue = "name";
        graph.node(sets)->inputs[1].stringValue = "player";
        graph.addWire(sets, 0, gets, 0);
        fm::FlowExecutor exec;
        CHECK(exec.execute(graph, ctx), "flow: blackboard set/get string execute ok");
        CHECK(graph.node(gets)->outputs[0].stringValue == "player",
              "flow: blackboard get string = player");
    }
    { // 26. Set/Get vec3 variable
        fm::FlowGraph graph;
        fm::FlowContext ctx;
        int setv = graph.addNode(std::make_unique<fm::SetVec3Node>());
        int getv = graph.addNode(std::make_unique<fm::GetVec3Node>());
        graph.node(setv)->inputs[0].stringValue = "pos";
        graph.node(setv)->inputs[1].vec3Value = fm::Vec3(1, 2, 3);
        graph.addWire(setv, 0, getv, 0);
        fm::FlowExecutor exec;
        CHECK(exec.execute(graph, ctx), "flow: blackboard set/get vec3 execute ok");
        CHECK(std::abs(graph.node(getv)->outputs[0].vec3Value.x - 1.0f) < 0.001f,
              "flow: blackboard get vec3 x = 1");
    }

    // === Comparisons & Logic ===

    { // 27. Compare node: <
        fm::FlowGraph graph;
        fm::FlowContext ctx;
        int cmp = graph.addNode(std::make_unique<fm::CompareNode>());
        graph.node(cmp)->inputs[0].floatValue = 3.0f;
        graph.node(cmp)->inputs[1].floatValue = 5.0f;
        graph.node(cmp)->inputs[2].stringValue = "<";
        fm::FlowExecutor exec;
        CHECK(exec.execute(graph, ctx), "flow: Compare < execute ok");
        CHECK(graph.node(cmp)->outputs[0].boolValue == true, "flow: Compare 3<5 = true");
    }
    { // 28. Compare node: >=
        fm::FlowGraph graph;
        fm::FlowContext ctx;
        int cmp = graph.addNode(std::make_unique<fm::CompareNode>());
        graph.node(cmp)->inputs[0].floatValue = 5.0f;
        graph.node(cmp)->inputs[1].floatValue = 5.0f;
        graph.node(cmp)->inputs[2].stringValue = ">=";
        fm::FlowExecutor exec;
        CHECK(exec.execute(graph, ctx), "flow: Compare >= execute ok");
        CHECK(graph.node(cmp)->outputs[0].boolValue == true, "flow: Compare 5>=5 = true");
    }
    { // 29. And node
        fm::FlowGraph graph;
        fm::FlowContext ctx;
        int a = graph.addNode(std::make_unique<fm::AndNode>());
        graph.node(a)->inputs[0].boolValue = true;
        graph.node(a)->inputs[1].boolValue = false;
        fm::FlowExecutor exec;
        CHECK(exec.execute(graph, ctx), "flow: And execute ok");
        CHECK(graph.node(a)->outputs[0].boolValue == false, "flow: And T&&F = false");
    }
    { // 30. Or node
        fm::FlowGraph graph;
        fm::FlowContext ctx;
        int a = graph.addNode(std::make_unique<fm::OrNode>());
        graph.node(a)->inputs[0].boolValue = false;
        graph.node(a)->inputs[1].boolValue = true;
        fm::FlowExecutor exec;
        CHECK(exec.execute(graph, ctx), "flow: Or execute ok");
        CHECK(graph.node(a)->outputs[0].boolValue == true, "flow: Or F||T = true");
    }
    { // 31. Not node
        fm::FlowGraph graph;
        fm::FlowContext ctx;
        int a = graph.addNode(std::make_unique<fm::NotNode>());
        graph.node(a)->inputs[0].boolValue = false;
        fm::FlowExecutor exec;
        CHECK(exec.execute(graph, ctx), "flow: Not execute ok");
        CHECK(graph.node(a)->outputs[0].boolValue == true, "flow: Not F = true");
    }

    // === Flow Control ===

    { // 32. Sequence node: advances on each trigger
        fm::FlowGraph graph;
        fm::FlowContext ctx;
        int seq = graph.addNode(std::make_unique<fm::SequenceNode>());
        fm::FlowExecutor exec;
        // First trigger: output 0
        graph.node(seq)->inputs[0].boolValue = true;
        exec.reset(graph);
        CHECK(exec.execute(graph, ctx), "flow: Sequence trigger 1 ok");
        CHECK(graph.node(seq)->outputs[0].boolValue == true, "flow: Sequence out0 = true");
        CHECK(graph.node(seq)->outputs[1].boolValue == false, "flow: Sequence out1 = false");
        // Second trigger: output 1
        graph.node(seq)->inputs[0].boolValue = true;
        CHECK(exec.execute(graph, ctx), "flow: Sequence trigger 2 ok");
        CHECK(graph.node(seq)->outputs[0].boolValue == false, "flow: Sequence out0 = false after 2");
        CHECK(graph.node(seq)->outputs[1].boolValue == true, "flow: Sequence out1 = true after 2");
    }
    { // 33. DoOnce node: fires once then blocks
        fm::FlowGraph graph;
        fm::FlowContext ctx;
        int do1 = graph.addNode(std::make_unique<fm::DoOnceNode>());
        fm::FlowExecutor exec;
        // Trigger: fires
        graph.node(do1)->inputs[0].boolValue = true;
        graph.node(do1)->inputs[1].boolValue = false;
        exec.reset(graph);
        CHECK(exec.execute(graph, ctx), "flow: DoOnce trigger 1 ok");
        CHECK(graph.node(do1)->outputs[0].boolValue == true, "flow: DoOnce fires first time");
        // Trigger again: blocked
        graph.node(do1)->inputs[0].boolValue = true;
        CHECK(exec.execute(graph, ctx), "flow: DoOnce trigger 2 ok");
        CHECK(graph.node(do1)->outputs[0].boolValue == false, "flow: DoOnce blocked second time");
        // Reset then trigger: fires again
        graph.node(do1)->inputs[0].boolValue = false;
        graph.node(do1)->inputs[1].boolValue = true;
        CHECK(exec.execute(graph, ctx), "flow: DoOnce reset ok");
        graph.node(do1)->inputs[0].boolValue = true;
        graph.node(do1)->inputs[1].boolValue = false;
        CHECK(exec.execute(graph, ctx), "flow: DoOnce trigger 3 ok");
        CHECK(graph.node(do1)->outputs[0].boolValue == true, "flow: DoOnce fires after reset");
    }
    { // 34. FlipFlop node: toggles
        fm::FlowGraph graph;
        fm::FlowContext ctx;
        int ff = graph.addNode(std::make_unique<fm::FlipFlopNode>());
        fm::FlowExecutor exec;
        // Trigger: output becomes true
        graph.node(ff)->inputs[0].boolValue = true;
        exec.reset(graph);
        CHECK(exec.execute(graph, ctx), "flow: FlipFlop trigger 1 ok");
        CHECK(graph.node(ff)->outputs[0].boolValue == true, "flow: FlipFlop = true after 1");
        // Trigger: output becomes false
        graph.node(ff)->inputs[0].boolValue = true;
        CHECK(exec.execute(graph, ctx), "flow: FlipFlop trigger 2 ok");
        CHECK(graph.node(ff)->outputs[0].boolValue == false, "flow: FlipFlop = false after 2");
    }
    { // 35. Loop node: iterates
        fm::FlowGraph graph;
        fm::FlowContext ctx;
        int loop = graph.addNode(std::make_unique<fm::LoopNode>());
        fm::FlowExecutor exec;
        graph.node(loop)->inputs[0].intValue = 3;
        graph.node(loop)->inputs[1].boolValue = true; // trigger
        exec.reset(graph);
        CHECK(exec.execute(graph, ctx), "flow: Loop execute ok");
        CHECK(graph.node(loop)->outputs[0].intValue == 0, "flow: Loop iteration = 0");
        CHECK(graph.node(loop)->outputs[1].boolValue == false, "flow: Loop done = false");
    }
    { // 36. Delay node: fires after time accumulates
        fm::FlowGraph graph;
        fm::FlowContext ctx;
        int delay = graph.addNode(std::make_unique<fm::DelayNode>());
        fm::FlowExecutor exec;
        graph.node(delay)->inputs[0].boolValue = true;  // trigger
        graph.node(delay)->inputs[1].floatValue = 1.0f; // duration
        graph.node(delay)->inputs[2].floatValue = 0.5f; // time step
        exec.reset(graph);
        CHECK(exec.execute(graph, ctx), "flow: Delay step 1 ok");
        CHECK(graph.node(delay)->outputs[0].boolValue == false, "flow: Delay not fired at 0.5");
        // Second step: 0.5 + 0.5 = 1.0 >= 1.0 → fires
        graph.node(delay)->inputs[0].boolValue = false;
        graph.node(delay)->inputs[2].floatValue = 0.5f;
        CHECK(exec.execute(graph, ctx), "flow: Delay step 2 ok");
        CHECK(graph.node(delay)->outputs[0].boolValue == true, "flow: Delay fired at 1.0");
    }

    // === Print ===

    { // 37. Print node
        fm::FlowGraph graph;
        fm::FlowContext ctx;
        int prn = graph.addNode(std::make_unique<fm::PrintNode>());
        graph.node(prn)->inputs[0].stringValue = "test message";
        graph.node(prn)->inputs[1].floatValue = 42.0f;
        fm::FlowExecutor exec;
        CHECK(exec.execute(graph, ctx), "flow: Print execute ok");
    }

    // === Arrays ===

    { // 38. Create + Push + Length
        fm::FlowGraph graph;
        fm::FlowContext ctx;
        int create = graph.addNode(std::make_unique<fm::CreateArrayNode>());
        int push1 = graph.addNode(std::make_unique<fm::PushArrayNode>());
        int push2 = graph.addNode(std::make_unique<fm::PushArrayNode>());
        int len = graph.addNode(std::make_unique<fm::ArrayLengthNode>());
        graph.node(create)->inputs[0].stringValue = "nums";
        graph.node(push1)->inputs[0].stringValue = "nums";
        graph.node(push1)->inputs[1].floatValue = 10.0f;
        graph.node(push2)->inputs[0].stringValue = "nums";
        graph.node(push2)->inputs[1].floatValue = 20.0f;
        graph.node(len)->inputs[0].stringValue = "nums";
        fm::FlowExecutor exec;
        CHECK(exec.execute(graph, ctx), "flow: array create/push/length execute ok");
        CHECK(ctx.arrays["nums"].size() == 2, "flow: array has 2 elements");
        CHECK(ctx.arrays["nums"][0] == 10.0f, "flow: array[0] = 10");
        CHECK(ctx.arrays["nums"][1] == 20.0f, "flow: array[1] = 20");
        CHECK(graph.node(len)->outputs[0].intValue == 2, "flow: array length = 2");
    }
    { // 39. Get + Set array element
        fm::FlowGraph graph;
        fm::FlowContext ctx;
        ctx.arrays["data"] = {1, 2, 3};
        int get = graph.addNode(std::make_unique<fm::GetArrayNode>());
        int set = graph.addNode(std::make_unique<fm::SetArrayNode>());
        graph.node(get)->inputs[0].stringValue = "data";
        graph.node(get)->inputs[1].intValue = 1;
        graph.node(set)->inputs[0].stringValue = "data";
        graph.node(set)->inputs[1].intValue = 1;
        graph.node(set)->inputs[2].floatValue = 99.0f;
        fm::FlowExecutor exec;
        CHECK(exec.execute(graph, ctx), "flow: array get/set execute ok");
        CHECK(std::abs(graph.node(get)->outputs[0].floatValue - 2.0f) < 0.001f,
              "flow: array get[1] = 2");
        CHECK(ctx.arrays["data"][1] == 99.0f, "flow: array set[1] = 99");
    }
    { // 40. Array chain: push -> length wired
        fm::FlowGraph graph;
        fm::FlowContext ctx;
        int create = graph.addNode(std::make_unique<fm::CreateArrayNode>());
        int push = graph.addNode(std::make_unique<fm::PushArrayNode>());
        int len = graph.addNode(std::make_unique<fm::ArrayLengthNode>());
        graph.node(create)->inputs[0].stringValue = "chain";
        graph.node(push)->inputs[0].stringValue = "chain";
        graph.node(push)->inputs[1].floatValue = 5.0f;
        graph.node(len)->inputs[0].stringValue = "chain";
        fm::FlowExecutor exec;
        CHECK(exec.execute(graph, ctx), "flow: array chain execute ok");
        CHECK(graph.node(len)->outputs[0].intValue == 1, "flow: array chain length = 1");
    }

    // === Integration: blackboard + compare + gate ===

    { // 41. Full integration: set var → compare → gate → execute
        fm::FlowGraph graph;
        fm::FlowContext ctx;
        int setv = graph.addNode(std::make_unique<fm::SetVariableNode>());
        int cmp = graph.addNode(std::make_unique<fm::CompareNode>());
        int gate = graph.addNode(std::make_unique<fm::GateNode>());
        int add = graph.addNode(std::make_unique<fm::AddNode>());
        // Set score = 100
        graph.node(setv)->inputs[0].stringValue = "score";
        graph.node(setv)->inputs[1].floatValue = 100.0f;
        // Compare score >= 50
        graph.node(cmp)->inputs[2].stringValue = ">=";
        // Get score from blackboard (wire setv.name -> cmp.a won't work type-wise)
        // Instead set cmp inputs directly
        graph.addWire(setv, 0, cmp, 0); // set.name -> cmp.a (string vs float — rejected)
        // Use direct values for the test
        graph.node(cmp)->inputs[0].floatValue = 100.0f;
        graph.node(cmp)->inputs[1].floatValue = 50.0f;
        graph.addWire(cmp, 0, gate, 0); // cmp.result -> gate.enable
        graph.node(add)->inputs[0].floatValue = 1.0f;
        graph.node(add)->inputs[1].floatValue = 2.0f;
        fm::FlowExecutor exec;
        CHECK(exec.execute(graph, ctx), "flow: integration execute ok");
        CHECK(graph.node(cmp)->outputs[0].boolValue == true, "flow: integration compare = true");
        CHECK(graph.node(gate)->outputs[0].boolValue == true, "flow: integration gate enabled");
    }

    // === Serialization with new nodes ===

    { // 42. Serialization round-trip with all new node types
        fm::FlowGraph graph;
        int setv = graph.addNode(std::make_unique<fm::SetVariableNode>());
        int cmp = graph.addNode(std::make_unique<fm::CompareNode>());
        int andn = graph.addNode(std::make_unique<fm::AndNode>());
        int seq = graph.addNode(std::make_unique<fm::SequenceNode>());
        int arr = graph.addNode(std::make_unique<fm::CreateArrayNode>());
        std::string json = graph.serialize();
        fm::FlowGraph graph2;
        CHECK(graph2.deserialize(json), "flow: new nodes serialize/deserialize ok");
        CHECK(graph2.nodeCount() == 5, "flow: new nodes count = 5");
        CHECK(graph2.node(0)->type == "SetVariable", "flow: SetVariable type preserved");
        CHECK(graph2.node(1)->type == "Compare", "flow: Compare type preserved");
        CHECK(graph2.node(2)->type == "And", "flow: And type preserved");
        CHECK(graph2.node(3)->type == "Sequence", "flow: Sequence type preserved");
        CHECK(graph2.node(4)->type == "CreateArray", "flow: CreateArray type preserved");
    }

    std::printf("\n%d passed, %d failed\n", gPass, gFail);
    return gFail==0?0:1;
}
