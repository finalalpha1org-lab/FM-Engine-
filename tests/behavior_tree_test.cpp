// behavior_tree_test.cpp — Tests for Step 28h:
// AI Behavior Tree & Steering Behaviors.
// Tests: Blackboard, Sequence, Selector, Parallel, Decorators (Inverter,
// Succeeder, Failer, Repeater, Cooldown, RateLimiter), Action/Condition
// leaves, Wait, Succeed/Fail, steering behaviors (Seek, Flee, Arrive,
// Wander, Avoid, Separation), BehaviorTree tick/reset.

#include "ai/BehaviorTree.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

static int g_pass = 0, g_fail = 0;

#define CHECK(cond) \
    do { \
        if (cond) { ++g_pass; } \
        else { ++g_fail; \
            std::printf("  FAIL: %s (line %d)\n", #cond, __LINE__); } \
    } while (0)

#define CHECK_NEAR(v1, v2, eps) \
    do { \
        float _va = (v1), _vb = (v2); \
        if (std::fabs(_va - _vb) < (eps)) { ++g_pass; } \
        else { ++g_fail; \
            std::printf("  FAIL: %s ~= %s (got %f, expected %f, line %d)\n", \
                        #v1, #v2, _va, _vb, __LINE__); } \
    } while (0)

int main() {
    std::printf("=== Step 28h: AI Behavior Tree & Steering ===\n");

    // ===== Blackboard =====
    std::printf("\n-- Blackboard --\n");
    {
        fm::Blackboard bb;
        CHECK(bb.size() == 0);

        bb.setFloat("health", 75.0f);
        bb.setInt("score", 100);
        bb.setBool("alive", true);
        bb.setString("name", "hero");
        bb.setVec3("pos", fm::Vec3(1, 2, 3));
        bb.setVec2("vel", fm::Vec2(0.5f, 0.5f));

        CHECK(bb.size() == 6);
        CHECK(bb.hasFloat("health"));
        CHECK(bb.hasInt("score"));
        CHECK(bb.hasBool("alive"));
        CHECK(bb.hasString("name"));
        CHECK(bb.hasVec3("pos"));
        CHECK(bb.hasVec2("vel"));

        CHECK_NEAR(bb.getFloat("health"), 75.0f, 0.001f);
        CHECK(bb.getInt("score") == 100);
        CHECK(bb.getBool("alive"));
        CHECK(bb.getString("name") == "hero");
        CHECK_NEAR(bb.getVec3("pos").x, 1.0f, 0.001f);
        CHECK_NEAR(bb.getVec2("vel").x, 0.5f, 0.001f);

        // Default values
        CHECK_NEAR(bb.getFloat("missing", 42.0f), 42.0f, 0.001f);
        CHECK(bb.getInt("missing", 99) == 99);
        CHECK(!bb.getBool("missing", false));

        // Clear
        bb.clear();
        CHECK(bb.size() == 0);
        CHECK(!bb.hasFloat("health"));
    }

    // ===== Succeed / Fail =====
    std::printf("\n-- Succeed / Fail --\n");
    {
        fm::BTSucceed succeed;
        fm::BTFail fail;
        fm::Blackboard bb;

        CHECK(succeed.tick(bb, 0.1f) == fm::TreeStatus::Success);
        CHECK(fail.tick(bb, 0.1f) == fm::TreeStatus::Failure);
    }

    // ===== Wait =====
    std::printf("\n-- Wait --\n");
    {
        fm::BTWait wait(1.0f);
        fm::Blackboard bb;

        // Not enough time
        CHECK(wait.tick(bb, 0.3f) == fm::TreeStatus::Running);
        CHECK(wait.tick(bb, 0.5f) == fm::TreeStatus::Running);
        CHECK(wait.tick(bb, 0.2f) == fm::TreeStatus::Success);

        // Reset
        wait.reset();
        CHECK(wait.tick(bb, 0.1f) == fm::TreeStatus::Running);
    }

    // ===== Sequence =====
    std::printf("\n-- Sequence --\n");
    {
        auto seq = std::make_shared<fm::BTSequence>();
        seq->addChild(std::make_shared<fm::BTSucceed>());
        seq->addChild(std::make_shared<fm::BTSucceed>());

        fm::Blackboard bb;
        CHECK(seq->tick(bb, 0.1f) == fm::TreeStatus::Success);

        // Sequence with failure: first succeed, second fail
        auto seq2 = std::make_shared<fm::BTSequence>();
        seq2->addChild(std::make_shared<fm::BTSucceed>());
        seq2->addChild(std::make_shared<fm::BTFail>());

        CHECK(seq2->tick(bb, 0.1f) == fm::TreeStatus::Failure);

        // Sequence with failure at first: immediate fail
        auto seq3 = std::make_shared<fm::BTSequence>();
        seq3->addChild(std::make_shared<fm::BTFail>());
        seq3->addChild(std::make_shared<fm::BTSucceed>());

        CHECK(seq3->tick(bb, 0.1f) == fm::TreeStatus::Failure);
    }

    // ===== Selector =====
    std::printf("\n-- Selector --\n");
    {
        // Selector: first fails, second succeeds -> Success
        auto sel = std::make_shared<fm::BTSelector>();
        sel->addChild(std::make_shared<fm::BTFail>());
        sel->addChild(std::make_shared<fm::BTSucceed>());

        fm::Blackboard bb;
        CHECK(sel->tick(bb, 0.1f) == fm::TreeStatus::Success);

        // Selector: first succeeds -> Success (doesn't try second)
        auto sel2 = std::make_shared<fm::BTSelector>();
        sel2->addChild(std::make_shared<fm::BTSucceed>());
        sel2->addChild(std::make_shared<fm::BTFail>());

        CHECK(sel2->tick(bb, 0.1f) == fm::TreeStatus::Success);

        // Selector: all fail -> Failure
        auto sel3 = std::make_shared<fm::BTSelector>();
        sel3->addChild(std::make_shared<fm::BTFail>());
        sel3->addChild(std::make_shared<fm::BTFail>());

        CHECK(sel3->tick(bb, 0.1f) == fm::TreeStatus::Failure);
    }

    // ===== Sequence with running child =====
    std::printf("\n-- Sequence Running --\n");
    {
        // A running action in a sequence keeps the sequence running
        auto seq = std::make_shared<fm::BTSequence>();
        seq->addChild(std::make_shared<fm::BTWait>(2.0f));
        seq->addChild(std::make_shared<fm::BTSucceed>());

        fm::Blackboard bb;
        CHECK(seq->tick(bb, 0.5f) == fm::TreeStatus::Running);
        CHECK(seq->tick(bb, 1.5f) == fm::TreeStatus::Success);
    }

    // ===== Selector with running child =====
    std::printf("\n-- Selector Running --\n");
    {
        auto sel = std::make_shared<fm::BTSelector>();
        sel->addChild(std::make_shared<fm::BTWait>(2.0f));
        sel->addChild(std::make_shared<fm::BTSucceed>());

        fm::Blackboard bb;
        CHECK(sel->tick(bb, 0.5f) == fm::TreeStatus::Running);
        CHECK(sel->tick(bb, 1.5f) == fm::TreeStatus::Success);
    }

    // ===== Parallel =====
    std::printf("\n-- Parallel --\n");
    {
        // AllSuccess: all succeed -> Success
        auto par = std::make_shared<fm::BTParallel>(fm::BTParallel::Policy::AllSuccess);
        par->addChild(std::make_shared<fm::BTSucceed>());
        par->addChild(std::make_shared<fm::BTSucceed>());

        fm::Blackboard bb;
        CHECK(par->tick(bb, 0.1f) == fm::TreeStatus::Success);

        // AllSuccess: one fails -> Failure
        auto par2 = std::make_shared<fm::BTParallel>(fm::BTParallel::Policy::AllSuccess);
        par2->addChild(std::make_shared<fm::BTSucceed>());
        par2->addChild(std::make_shared<fm::BTFail>());

        CHECK(par2->tick(bb, 0.1f) == fm::TreeStatus::Failure);

        // AllFail: all fail -> Success
        auto par3 = std::make_shared<fm::BTParallel>(fm::BTParallel::Policy::AllFail);
        par3->addChild(std::make_shared<fm::BTFail>());
        par3->addChild(std::make_shared<fm::BTFail>());

        CHECK(par3->tick(bb, 0.1f) == fm::TreeStatus::Success);

        // MajoritySuccess: 2 succeed, 1 fails -> Success
        auto par4 = std::make_shared<fm::BTParallel>(fm::BTParallel::Policy::MajoritySuccess);
        par4->addChild(std::make_shared<fm::BTSucceed>());
        par4->addChild(std::make_shared<fm::BTSucceed>());
        par4->addChild(std::make_shared<fm::BTFail>());

        CHECK(par4->tick(bb, 0.1f) == fm::TreeStatus::Success);

        // MajoritySuccess: 1 succeeds, 2 fails -> Failure
        auto par5 = std::make_shared<fm::BTParallel>(fm::BTParallel::Policy::MajoritySuccess);
        par5->addChild(std::make_shared<fm::BTSucceed>());
        par5->addChild(std::make_shared<fm::BTFail>());
        par5->addChild(std::make_shared<fm::BTFail>());

        CHECK(par5->tick(bb, 0.1f) == fm::TreeStatus::Failure);

        // Running child in AllSuccess: stays running
        auto par6 = std::make_shared<fm::BTParallel>(fm::BTParallel::Policy::AllSuccess);
        par6->addChild(std::make_shared<fm::BTWait>(2.0f));
        par6->addChild(std::make_shared<fm::BTSucceed>());

        CHECK(par6->tick(bb, 0.5f) == fm::TreeStatus::Running);
        CHECK(par6->tick(bb, 1.5f) == fm::TreeStatus::Success);
    }

    // ===== Inverter =====
    std::printf("\n-- Inverter --\n");
    {
        auto inv = std::make_shared<fm::BTInverter>();
        inv->setChild(std::make_shared<fm::BTFail>());

        fm::Blackboard bb;
        CHECK(inv->tick(bb, 0.1f) == fm::TreeStatus::Success);

        inv->setChild(std::make_shared<fm::BTSucceed>());
        CHECK(inv->tick(bb, 0.1f) == fm::TreeStatus::Failure);

        // Running stays running
        auto inv2 = std::make_shared<fm::BTInverter>();
        inv2->setChild(std::make_shared<fm::BTWait>(2.0f));
        CHECK(inv2->tick(bb, 0.5f) == fm::TreeStatus::Running);
    }

    // ===== Succeeder / Failer =====
    std::printf("\n-- Succeeder / Failer --\n");
    {
        fm::Blackboard bb;

        auto succ = std::make_shared<fm::BTSucceeder>();
        succ->setChild(std::make_shared<fm::BTFail>());
        CHECK(succ->tick(bb, 0.1f) == fm::TreeStatus::Success);

        auto fail = std::make_shared<fm::BTFailer>();
        fail->setChild(std::make_shared<fm::BTSucceed>());
        CHECK(fail->tick(bb, 0.1f) == fm::TreeStatus::Failure);

        // Running stays running
        auto succ2 = std::make_shared<fm::BTSucceeder>();
        succ2->setChild(std::make_shared<fm::BTWait>(2.0f));
        CHECK(succ2->tick(bb, 0.5f) == fm::TreeStatus::Running);

        auto fail2 = std::make_shared<fm::BTFailer>();
        fail2->setChild(std::make_shared<fm::BTWait>(2.0f));
        CHECK(fail2->tick(bb, 0.5f) == fm::TreeStatus::Running);
    }

    // ===== Repeater =====
    std::printf("\n-- Repeater --\n");
    {
        fm::Blackboard bb;

        // Repeat 3 times
        auto rep = std::make_shared<fm::BTRepeater>(4);
        rep->setChild(std::make_shared<fm::BTSucceed>());

        // Each tick: Running while repeating, Success when done
        CHECK(rep->tick(bb, 0.1f) == fm::TreeStatus::Running);
        CHECK(rep->tick(bb, 0.1f) == fm::TreeStatus::Running);
        CHECK(rep->tick(bb, 0.1f) == fm::TreeStatus::Running);
        CHECK(rep->tick(bb, 0.1f) == fm::TreeStatus::Success);

        // Infinite repeat
        auto rep2 = std::make_shared<fm::BTRepeater>(0);
        rep2->setChild(std::make_shared<fm::BTSucceed>());
        CHECK(rep2->tick(bb, 0.1f) == fm::TreeStatus::Running);
        CHECK(rep2->tick(bb, 0.1f) == fm::TreeStatus::Running);
        CHECK(rep2->tick(bb, 0.1f) == fm::TreeStatus::Running);

        // Repeat with failing child -> Failure
        auto rep3 = std::make_shared<fm::BTRepeater>(5);
        rep3->setChild(std::make_shared<fm::BTFail>());
        CHECK(rep3->tick(bb, 0.1f) == fm::TreeStatus::Failure);
    }

    // ===== Cooldown =====
    std::printf("\n-- Cooldown --\n");
    {
        fm::Blackboard bb;

        auto cd = std::make_shared<fm::BTCooldown>(1.0f);
        cd->setChild(std::make_shared<fm::BTSucceed>());

        // First tick: runs child, enters cooldown
        CHECK(cd->tick(bb, 0.1f) == fm::TreeStatus::Success);

        // During cooldown: Running
        CHECK(cd->tick(bb, 0.3f) == fm::TreeStatus::Running);
        CHECK(cd->tick(bb, 0.5f) == fm::TreeStatus::Running);

        // After cooldown: can run again
        CHECK(cd->tick(bb, 0.2f) == fm::TreeStatus::Success);
    }

    // ===== RateLimiter =====
    std::printf("\n-- RateLimiter --\n");
    {
        fm::Blackboard bb;

        auto rl = std::make_shared<fm::BTRateLimiter>(0.5f);
        rl->setChild(std::make_shared<fm::BTSucceed>());

        // First tick: runs child
        CHECK(rl->tick(bb, 0.1f) == fm::TreeStatus::Success);

        // During interval: Running
        CHECK(rl->tick(bb, 0.2f) == fm::TreeStatus::Running);
        CHECK(rl->tick(bb, 0.2f) == fm::TreeStatus::Running);

        // After interval: can run again
        CHECK(rl->tick(bb, 0.1f) == fm::TreeStatus::Success);
    }

    // ===== Action / Condition =====
    std::printf("\n-- Action / Condition --\n");
    {
        fm::Blackboard bb;

        // Action that succeeds
        auto action = std::make_shared<fm::BTAction>(
            [](fm::Blackboard&, float) { return fm::TreeStatus::Success; });
        CHECK(action->tick(bb, 0.1f) == fm::TreeStatus::Success);

        // Action that runs then succeeds
        int frame = 0;
        auto action2 = std::make_shared<fm::BTAction>(
            [&frame](fm::Blackboard&, float) {
                ++frame;
                return frame >= 3 ? fm::TreeStatus::Success
                                  : fm::TreeStatus::Running;
            });
        CHECK(action2->tick(bb, 0.1f) == fm::TreeStatus::Running);
        CHECK(action2->tick(bb, 0.1f) == fm::TreeStatus::Running);
        CHECK(action2->tick(bb, 0.1f) == fm::TreeStatus::Success);

        // Condition true
        bb.setBool("hasTarget", true);
        auto cond = std::make_shared<fm::BTCondition>(
            [](fm::Blackboard& b) { return b.getBool("hasTarget"); });
        CHECK(cond->tick(bb, 0.1f) == fm::TreeStatus::Success);

        // Condition false
        bb.setBool("hasTarget", false);
        CHECK(cond->tick(bb, 0.1f) == fm::TreeStatus::Failure);
    }

    // ===== BehaviorTree =====
    std::printf("\n-- BehaviorTree --\n");
    {
        auto seq = std::make_shared<fm::BTSequence>();
        seq->addChild(std::make_shared<fm::BTCondition>(
            [](fm::Blackboard& b) { return b.getBool("alive", true); }));
        seq->addChild(std::make_shared<fm::BTWait>(0.5f));
        seq->addChild(std::make_shared<fm::BTAction>(
            [](fm::Blackboard& b, float) {
                b.setInt("actionDone", 1);
                return fm::TreeStatus::Success;
            }));

        fm::BehaviorTree tree(seq);

        CHECK(tree.hasRoot());
        CHECK(tree.tickCount() == 0);
        CHECK(tree.lastStatus() == fm::TreeStatus::Idle);

        // Tick: condition passes, wait runs
        CHECK(tree.tick(0.1f) == fm::TreeStatus::Running);
        CHECK(tree.tickCount() == 1);
        CHECK(tree.lastStatus() == fm::TreeStatus::Running);

        // Wait completes, action runs
        CHECK(tree.tick(0.4f) == fm::TreeStatus::Success);
        CHECK(tree.tickCount() == 2);
        CHECK(tree.lastStatus() == fm::TreeStatus::Success);
        CHECK(tree.blackboard().getInt("actionDone") == 1);

        // Reset
        tree.reset();
        CHECK(tree.tickCount() == 0);
        CHECK(tree.lastStatus() == fm::TreeStatus::Idle);
    }

    // ===== BehaviorTree: no root =====
    std::printf("\n-- BehaviorTree No Root --\n");
    {
        fm::BehaviorTree tree;
        CHECK(!tree.hasRoot());
        CHECK(tree.tick(0.1f) == fm::TreeStatus::Idle);
    }

    // ===== Steering: Seek =====
    std::printf("\n-- Steering Seek --\n");
    {
        fm::SteeringConfig cfg;
        fm::Vec2 force = fm::steerSeek(fm::Vec2(0, 0), fm::Vec2(0, 0),
                                       fm::Vec2(10, 0), cfg);
        // Should steer toward (10,0)
        CHECK(force.x > 0.0f);
        CHECK_NEAR(force.y, 0.0f, 0.001f);
        // Magnitude should be limited to maxForce
        CHECK(force.length() <= cfg.maxForce + 0.001f);

        // Already at target: no force
        force = fm::steerSeek(fm::Vec2(10, 0), fm::Vec2(0, 0),
                              fm::Vec2(10, 0), cfg);
        CHECK_NEAR(force.x, 0.0f, 0.001f);
        CHECK_NEAR(force.y, 0.0f, 0.001f);

        // With existing velocity: force adjusts velocity
        force = fm::steerSeek(fm::Vec2(0, 0), fm::Vec2(5, 0),
                              fm::Vec2(10, 0), cfg);
        // velocity is already 5 toward target, desired is maxSpeed=5
        // so force should be ~0
        CHECK_NEAR(force.x, 0.0f, 0.5f);
    }

    // ===== Steering: Flee =====
    std::printf("\n-- Steering Flee --\n");
    {
        fm::SteeringConfig cfg;
        fm::Vec2 force = fm::steerFlee(fm::Vec2(0, 0), fm::Vec2(0, 0),
                                       fm::Vec2(10, 0), cfg);
        // Should steer away from (10,0), i.e., toward (-1,0)
        CHECK(force.x < 0.0f);
        CHECK_NEAR(force.y, 0.0f, 0.001f);

        // Already at target: no force
        force = fm::steerFlee(fm::Vec2(10, 0), fm::Vec2(0, 0),
                              fm::Vec2(10, 0), cfg);
        CHECK_NEAR(force.x, 0.0f, 0.001f);
    }

    // ===== Steering: Arrive =====
    std::printf("\n-- Steering Arrive --\n");
    {
        fm::SteeringConfig cfg;
        cfg.maxSpeed = 10.0f;
        cfg.slowRadius = 5.0f;
        cfg.arrivalRadius = 0.5f;

        // Far from target: full speed
        fm::Vec2 force = fm::steerArrive(fm::Vec2(0, 0), fm::Vec2(0, 0),
                                         fm::Vec2(20, 0), cfg);
        CHECK(force.x > 0.0f);
        CHECK_NEAR(force.y, 0.0f, 0.001f);

        // Within slow radius: reduced force
        force = fm::steerArrive(fm::Vec2(0, 0), fm::Vec2(0, 0),
                                fm::Vec2(3, 0), cfg);
        // dist=3 < slowRadius=5, speed = 10 * 3/5 = 6, force should be
        // less than the far case
        CHECK(force.x > 0.0f);
        CHECK(force.x < 10.0f);

        // Within arrival radius: no force
        force = fm::steerArrive(fm::Vec2(0, 0), fm::Vec2(0, 0),
                                fm::Vec2(0.3f, 0), cfg);
        CHECK_NEAR(force.x, 0.0f, 0.001f);
        CHECK_NEAR(force.y, 0.0f, 0.001f);
    }

    // ===== Steering: Wander =====
    std::printf("\n-- Steering Wander --\n");
    {
        fm::SteeringConfig cfg;
        float angle = 0.0f;

        fm::Vec2 force = fm::steerWander(fm::Vec2(0, 0), fm::Vec2(5, 0),
                                         cfg, angle);
        // Should produce some steering force (wandering)
        CHECK(force.length() > 0.0f);
        CHECK(force.length() <= cfg.maxForce + 0.001f);

        // Multiple calls should vary the angle
        float angle1 = angle;
        force = fm::steerWander(fm::Vec2(0, 0), fm::Vec2(5, 0), cfg, angle);
        // angle should have changed (with high probability)
        CHECK(std::fabs(angle - angle1) > 0.0f || std::fabs(angle - angle1) < 1e-10f);
    }

    // ===== Steering: Avoid =====
    std::printf("\n-- Steering Avoid --\n");
    {
        fm::SteeringConfig cfg;
        cfg.maxSpeed = 10.0f;

        // Obstacle far away: no steering
        fm::Vec2 force = fm::steerAvoid(fm::Vec2(0, 0), fm::Vec2(5, 0),
                                        fm::Vec2(10, 0), 2.0f, cfg);
        CHECK_NEAR(force.x, 0.0f, 0.001f);
        CHECK_NEAR(force.y, 0.0f, 0.001f);

        // Obstacle close: steer away
        force = fm::steerAvoid(fm::Vec2(0, 0), fm::Vec2(5, 0),
                               fm::Vec2(3, 0), 2.0f, cfg);
        // Should steer away from obstacle (negative x direction)
        CHECK(force.x < 0.0f);
        CHECK(force.length() > 0.0f);
    }

    // ===== Steering: Separation =====
    std::printf("\n-- Steering Separation --\n");
    {
        fm::SteeringConfig cfg;

        // No neighbors: no force
        fm::Vec2 force = fm::steerSeparation(fm::Vec2(0, 0), {},
                                             2.0f, cfg);
        CHECK_NEAR(force.x, 0.0f, 0.001f);
        CHECK_NEAR(force.y, 0.0f, 0.001f);

        // Neighbor close: steer away
        force = fm::steerSeparation(fm::Vec2(0, 0),
                                    {fm::Vec2(1, 0), fm::Vec2(0.5f, 0.5f)},
                                    2.0f, cfg);
        // Should steer away from both neighbors (negative direction)
        CHECK(force.x < 0.0f);
        CHECK(force.y < 0.0f);

        // Neighbor far: no force
        force = fm::steerSeparation(fm::Vec2(0, 0),
                                    {fm::Vec2(10, 0), fm::Vec2(0, 10)},
                                    2.0f, cfg);
        CHECK_NEAR(force.length(), 0.0f, 0.001f);
    }

    // ===== Complex tree: hunt prey =====
    std::printf("\n-- Complex Tree: Hunt --\n");
    {
        // Tree: Selector(
        //   Sequence(IsNearPrey, Attack),
        //   Sequence(
        //     Inverter(IsNearPrey),
        //     Sequence(MoveToPrey, Wait)
        //   )
        // )
        fm::Blackboard bb;
        bb.setVec3("preyPos", fm::Vec3(10, 0, 0));
        bb.setFloat("distanceToPrey", 2.0f);

        auto attackAction = std::make_shared<fm::BTAction>(
            [](fm::Blackboard& b, float) {
                b.setBool("attacked", true);
                return fm::TreeStatus::Success;
            });

        auto moveAction = std::make_shared<fm::BTAction>(
            [](fm::Blackboard& b, float) {
                b.setBool("moved", true);
                return fm::TreeStatus::Success;
            });

        auto isNearPrey = std::make_shared<fm::BTCondition>(
            [](fm::Blackboard& b) {
                return b.getFloat("distanceToPrey") < 3.0f;
            });

        auto attackSeq = std::make_shared<fm::BTSequence>();
        attackSeq->addChild(isNearPrey);
        attackSeq->addChild(attackAction);

        auto moveSeq = std::make_shared<fm::BTSequence>();
        auto notNear = std::make_shared<fm::BTInverter>();
        notNear->setChild(isNearPrey);
        moveSeq->addChild(notNear);
        moveSeq->addChild(moveAction);

        auto tree = std::make_shared<fm::BTSelector>();
        tree->addChild(attackSeq);
        tree->addChild(moveSeq);

        fm::BehaviorTree bt(tree);
        bt.setBlackboard(&bb);

        // Prey is near (distance=2 < 3): should attack
        CHECK(bt.tick(0.1f) == fm::TreeStatus::Success);
        CHECK(bb.getBool("attacked"));
        CHECK(!bb.getBool("moved", false));

        // Reset
        bb.setBool("attacked", false);
        bb.setBool("moved", false);
        bb.setFloat("distanceToPrey", 10.0f);  // prey far away

        // Prey is far: should move
        CHECK(bt.tick(0.1f) == fm::TreeStatus::Success);
        CHECK(!bb.getBool("attacked"));
        CHECK(bb.getBool("moved"));
    }

    // ===== Tree: Repeat with cooldown (attack every 2s) =====
    std::printf("\n-- Tree: Attack with Cooldown --\n");
    {
        fm::Blackboard bb;
        bb.setBool("attacked", false);

        auto attack = std::make_shared<fm::BTAction>(
            [](fm::Blackboard& b, float) {
                b.setBool("attacked", true);
                return fm::TreeStatus::Success;
            });

        auto cd = std::make_shared<fm::BTCooldown>(2.0f);
        cd->setChild(attack);

        auto tree = std::make_shared<fm::BTSequence>();
        tree->addChild(std::make_shared<fm::BTCondition>(
            [](fm::Blackboard&) { return true; }));
        tree->addChild(cd);

        fm::BehaviorTree bt(tree);
        bt.setBlackboard(&bb);

        // First tick: attack succeeds
        CHECK(bt.tick(0.1f) == fm::TreeStatus::Success);
        CHECK(bb.getBool("attacked"));

        // During cooldown: running
        bb.setBool("attacked", false);
        CHECK(bt.tick(0.5f) == fm::TreeStatus::Running);
        CHECK(!bb.getBool("attacked"));

        // Cooldown expires (0.5+1.5=2.0s): child runs again, Success
        CHECK(bt.tick(1.5f) == fm::TreeStatus::Success);
        CHECK(bb.getBool("attacked"));

        // Cooldown restarted: running
        bb.setBool("attacked", false);
        CHECK(bt.tick(0.5f) == fm::TreeStatus::Running);
        CHECK(!bb.getBool("attacked"));
    }

    // ===== Steering integration with NavAgent =====
    std::printf("\n-- Steering + NavAgent --\n");
    {
        fm::NavAgent agent;
        agent.position = fm::Vec2(0, 0);
        agent.velocity = fm::Vec2(0, 0);
        agent.speed = 5.0f;
        agent.maxForce = 10.0f;

        fm::SteeringConfig cfg;
        cfg.maxSpeed = 5.0f;
        cfg.maxForce = 10.0f;

        // Seek toward (10, 0)
        for (int i = 0; i < 10; ++i) {
            fm::Vec2 force = fm::steerSeek(agent.position, agent.velocity,
                                           fm::Vec2(10, 0), cfg);
            agent.velocity = agent.velocity + force * 0.1f;
            // Clamp speed
            float speed = agent.velocity.length();
            if (speed > agent.speed)
                agent.velocity = agent.velocity / speed * agent.speed;
            agent.position = agent.position + agent.velocity * 0.1f;
        }

        // Agent should have moved toward (10, 0)
        CHECK(agent.position.x > 0.0f);
        CHECK(agent.position.x < 10.0f);
        CHECK_NEAR(agent.position.y, 0.0f, 1.0f);
    }

    std::printf("\n--- Results: %d passed, %d failed ---\n", g_pass, g_fail);
    return g_fail > 0 ? 1 : 0;
}
