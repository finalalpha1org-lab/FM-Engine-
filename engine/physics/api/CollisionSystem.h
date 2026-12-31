#pragma once
// FM Engine — contact begin/end tracking (engine/physics/api/CollisionSystem.h)
//
// Every backend reports the pairs that touch after a step. The
// CollisionSystem turns those reports into "entered" and "exited" events
// (Godot's body_entered and body_exited). Solvers may skip a pair whose
// bodies are all at rest (sleeping, or sleeping against a static body). Such
// a previously touching pair is kept as touching, so that a resting stack
// does not "exit". Before the backend split the editor kept only
// sleeping-vs-sleeping pairs, so FM emitted a false body_exited whenever a
// body fell asleep on the floor.

#include "physics/api/PhysicsBackend.h"

#include <algorithm>
#include <set>
#include <utility>
#include <vector>

namespace fm::physics {

class CollisionSystem {
public:
    using Pair = std::pair<BodyId, BodyId>;  // first < second

    struct Event {
        BodyId a = kInvalidBody;
        BodyId b = kInvalidBody;
        bool entered = true;  // false = exited
    };

    static Pair makePair(BodyId a, BodyId b) { return {std::min(a, b), std::max(a, b)}; }

    void beginStep() { now_.clear(); }
    void report(BodyId a, BodyId b) {
        if (a == b || a == kInvalidBody || b == kInvalidBody) return;
        now_.insert(makePair(a, b));
    }

    // Diff this step's pairs against the previous step. `backend` is used to
    // keep sleeping pairs and to drop pairs whose bodies were removed.
    std::vector<Event> endStep(const PhysicsBackend& backend) {
        for (const auto& p : touching_) {
            BodyState sa, sb;
            if (backend.getState(p.first, sa) && backend.getState(p.second, sb) && atRest(sa) && atRest(sb))
                now_.insert(p);
        }
        std::vector<Event> ev;
        for (const auto& p : now_)
            if (!touching_.count(p)) ev.push_back({p.first, p.second, true});
        for (const auto& p : touching_)
            if (!now_.count(p)) ev.push_back({p.first, p.second, false});
        touching_ = now_;
        return ev;
    }

    // A removed body leaves without an "exited" event (it no longer exists).
    void forgetBody(BodyId id) {
        for (auto it = touching_.begin(); it != touching_.end();)
            it = (it->first == id || it->second == id) ? touching_.erase(it) : std::next(it);
    }

    bool isTouching(BodyId a, BodyId b) const { return touching_.count(makePair(a, b)) != 0; }
    const std::set<Pair>& touching() const { return touching_; }
    void clear() { now_.clear(); touching_.clear(); }

private:
    // Static bodies never move, so a sleeping body resting on one is still in
    // contact even if the solver skips the pair.
    static bool atRest(const BodyState& s) { return s.sleeping || s.motion == MotionType::Static; }

    std::set<Pair> now_;
    std::set<Pair> touching_;
};

}  // namespace fm::physics
