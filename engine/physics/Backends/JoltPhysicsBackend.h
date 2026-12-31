#pragma once
// FM Engine — Jolt Physics backend "jolt" (engine/physics/Backends/JoltPhysicsBackend.h)
//
// Optional, source-level integration of Jolt Physics (third_party/Jolt, MIT,
// see THIRD_PARTY_NOTICES.md). Compiled only when FM_ENABLE_JOLT=1:
//   native: cmake -DFM_ENABLE_JOLT=ON   (default ON; OFF builds everything else)
//   web:    FM_ENABLE_JOLT=1 web-preview/build-wasm.sh   (default 1)
// No Jolt header leaks out of JoltPhysicsBackend.cpp. FM code reaches Jolt only
// through physics::PhysicsBackend and physics::PhysicsWorld::create("jolt", ...).
//
// Threading: native builds step on JPH::JobSystemThreadPool. On the Web
// (single-threaded WASI) they step on JPH::JobSystemSingleThreaded. Contacts
// are collected under a mutex and reported after Update() returns, on the
// calling thread.

#include "physics/api/PhysicsBackend.h"

#include <memory>

namespace fm::physics {

#if defined(FM_ENABLE_JOLT) && FM_ENABLE_JOLT
std::unique_ptr<PhysicsBackend> createJoltPhysicsBackend();
const char* joltPhysicsVersion();
#endif

}  // namespace fm::physics
