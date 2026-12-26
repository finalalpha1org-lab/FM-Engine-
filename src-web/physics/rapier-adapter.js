// ============================================================================
// FM Engine — Rapier 3D WASM Adapter (src-web/physics/rapier-adapter.js)
// Uses @dimforge/rapier3d-compat (inline base64 WASM, iframe-safe)
// ============================================================================
import RAPIER from '@dimforge/rapier3d-compat';

const DEG2RAD = Math.PI / 180;
const RAD2DEG = 180 / Math.PI;
let rapierInit = null;

function ensureRapier() {
  if (!rapierInit) rapierInit = RAPIER.init();
  return rapierInit;
}
function eulerDegToQuat(rot) {
  const rx = (rot[0] || 0) * DEG2RAD * 0.5;
  const ry = (rot[1] || 0) * DEG2RAD * 0.5;
  const rz = (rot[2] || 0) * DEG2RAD * 0.5;
  const cx = Math.cos(rx), sx = Math.sin(rx);
  const cy = Math.cos(ry), sy = Math.sin(ry);
  const cz = Math.cos(rz), sz = Math.sin(rz);
  return {
    x: cy * sx * cz + sy * cx * sz,
    y: sy * cx * cz - cy * sx * sz,
    z: cy * cx * sz - sy * sx * cz,
    w: cy * cx * cz + sy * sx * sz,
  };
}
function quatToEulerDeg(x, y, z, w) {
  const sinr = 2 * (w * x + y * z);
  const cosr = 1 - 2 * (x * x + y * y);
  const rx = Math.atan2(sinr, cosr);
  const sinp = 2 * (w * y - z * x);
  const ry = Math.abs(sinp) >= 1 ? Math.sign(sinp) * (Math.PI / 2) : Math.asin(sinp);
  const siny = 2 * (w * z + x * y);
  const cosy = 1 - 2 * (y * y + z * z);
  const rz = Math.atan2(siny, cosy);
  return [rx * RAD2DEG, ry * RAD2DEG, rz * RAD2DEG];
}

export async function createRapierAdapter(opts = {}) {
  await ensureRapier();
  const world = new RAPIER.World({ x: 0, y: opts.gravity ?? -9.81, z: 0 });
  const eventQueue = new RAPIER.EventQueue(true);
  const bodies = new Map();
  const colliderToId = new Map();
  const contacts = [];

  return {
    name: 'rapier',
    createBody(desc) {
      const q = eulerDegToQuat(desc.rot || [0, 0, 0]);
      const rbDesc = (desc.isStatic ? RAPIER.RigidBodyDesc.fixed() : RAPIER.RigidBodyDesc.dynamic())
        .setTranslation(desc.pos[0], desc.pos[1], desc.pos[2])
        .setRotation(q);
      const rb = world.createRigidBody(rbDesc);

      let colDesc;
      if (desc.shape === 'sphere') colDesc = RAPIER.ColliderDesc.ball(Math.max(0.05, desc.radius || 0.5));
      else if (desc.shape === 'cylinder') colDesc = RAPIER.ColliderDesc.cylinder(Math.max(0.05, desc.cylHalfHeight || 0.5), Math.max(0.05, desc.cylRadius || 0.5));
      else {
        const he = desc.halfExtents || [0.5, 0.5, 0.5];
        colDesc = RAPIER.ColliderDesc.cuboid(he[0], he[1], he[2]);
      }
      colDesc.setFriction(desc.friction ?? 0.5)
        .setRestitution(desc.restitution ?? 0.35)
        .setActiveEvents(RAPIER.ActiveEvents.COLLISION_EVENTS);
      if (!desc.isStatic && desc.mass) colDesc.setMass(Math.max(0.05, desc.mass));
      const col = world.createCollider(colDesc, rb);
      bodies.set(desc.id, rb);
      colliderToId.set(col.handle, desc.id);
    },
    step(dt) {
      world.timestep = Math.min(0.05, Math.max(1 / 120, dt));
      world.step(eventQueue);
      eventQueue.drainCollisionEvents((h1, h2, started) => {
        if (started) {
          const a = colliderToId.get(h1), b = colliderToId.get(h2);
          if (a !== undefined && b !== undefined) contacts.push({ a, b });
        }
      });
    },
    getBodyState(id) {
      const rb = bodies.get(id);
      if (!rb) return null;
      const p = rb.translation();
      const q = rb.rotation();
      const v = rb.linvel();
      const w = rb.angvel();
      return {
        pos: [p.x, p.y, p.z],
        rot: quatToEulerDeg(q.x, q.y, q.z, q.w),
        vel: [v.x, v.y, v.z],
        angVel: [w.x, w.y, w.z],
        sleeping: rb.isSleeping(),
      };
    },
    setBodyTransform(id, pos, rot) {
      const rb = bodies.get(id);
      if (!rb) return;
      rb.setTranslation({ x: pos[0], y: pos[1], z: pos[2] }, true);
      rb.setRotation(eulerDegToQuat(rot || [0, 0, 0]), true);
    },
    applyImpulse(id, vec) {
      const rb = bodies.get(id);
      if (!rb) return;
      rb.applyImpulse({ x: vec[0], y: vec[1], z: vec[2] }, true);
    },
    setVelocity(id, vec) {
      const rb = bodies.get(id);
      if (!rb) return;
      rb.setLinvel({ x: vec[0], y: vec[1], z: vec[2] }, true);
    },
    drainContacts() {
      const out = contacts.slice();
      contacts.length = 0;
      return out;
    },
    dispose() {
      world.free();
      bodies.clear();
      colliderToId.clear();
      contacts.length = 0;
    },
  };
}
