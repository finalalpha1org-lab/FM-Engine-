// ============================================================================
// FM Engine — Jolt Physics WASM Adapter (src-web/physics/jolt-adapter.js)
// Uses jolt-physics/wasm-compat (single-threaded, inline base64 WASM, no COOP/COEP)
// ============================================================================
import initJolt from 'jolt-physics/wasm-compat';

const DEG2RAD = Math.PI / 180;
const RAD2DEG = 180 / Math.PI;
const LAYER_NON_MOVING = 0;
const LAYER_MOVING = 1;
const NUM_LAYERS = 2;

let joltPromise = null;
function getJolt() {
  if (!joltPromise) joltPromise = initJolt();
  return joltPromise;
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

export async function createJoltAdapter(opts = {}) {
  const Jolt = await getJolt();
  const objectFilter = new Jolt.ObjectLayerPairFilterTable(NUM_LAYERS);
  objectFilter.EnableCollision(LAYER_NON_MOVING, LAYER_MOVING);
  objectFilter.EnableCollision(LAYER_MOVING, LAYER_MOVING);

  const bpInterface = new Jolt.BroadPhaseLayerInterfaceTable(NUM_LAYERS, 2);
  bpInterface.MapObjectToBroadPhaseLayer(LAYER_NON_MOVING, new Jolt.BroadPhaseLayer(0));
  bpInterface.MapObjectToBroadPhaseLayer(LAYER_MOVING, new Jolt.BroadPhaseLayer(1));

  const ovbFilter = new Jolt.ObjectVsBroadPhaseLayerFilterTable(bpInterface, 2, objectFilter, NUM_LAYERS);
  const settings = new Jolt.JoltSettings();
  settings.mObjectLayerPairFilter = objectFilter;
  settings.mBroadPhaseLayerInterface = bpInterface;
  settings.mObjectVsBroadPhaseLayerFilter = ovbFilter;

  const joltInterface = new Jolt.JoltInterface(settings);
  const system = joltInterface.GetPhysicsSystem();
  system.SetGravity(new Jolt.Vec3(0, opts.gravity ?? -9.81, 0));
  const bodyInterface = system.GetBodyInterface();
  const bodies = new Map(); // id -> Jolt.Body

  return {
    name: 'jolt',
    createBody(desc) {
      let shape;
      if (desc.shape === 'sphere') {
        shape = new Jolt.SphereShape(Math.max(0.05, desc.radius || 0.5));
      } else if (desc.shape === 'cylinder') {
        shape = new Jolt.CylinderShape(Math.max(0.05, desc.cylHalfHeight || 0.5), Math.max(0.05, desc.cylRadius || 0.5));
      } else {
        const he = desc.halfExtents || [0.5, 0.5, 0.5];
        shape = new Jolt.BoxShape(new Jolt.Vec3(he[0], he[1], he[2]), 0.02);
      }
      const q = eulerDegToQuat(desc.rot || [0, 0, 0]);
      const motion = desc.isStatic ? Jolt.EMotionType_Static : Jolt.EMotionType_Dynamic;
      const layer = desc.isStatic ? LAYER_NON_MOVING : LAYER_MOVING;
      const creation = new Jolt.BodyCreationSettings(
        shape,
        new Jolt.RVec3(desc.pos[0], desc.pos[1], desc.pos[2]),
        new Jolt.Quat(q.x, q.y, q.z, q.w),
        motion,
        layer
      );
      creation.mFriction = desc.friction ?? 0.5;
      creation.mRestitution = desc.restitution ?? 0.35;
      if (!desc.isStatic) {
        creation.mOverrideMassProperties = Jolt.EOverrideMassProperties_CalculateInertia;
        creation.mMassPropertiesOverride.mMass = Math.max(0.05, desc.mass || 1);
      }
      const body = bodyInterface.CreateBody(creation);
      bodyInterface.AddBody(body.GetID(), Jolt.EActivation_Activate);
      Jolt.destroy(creation);
      bodies.set(desc.id, body);
    },
    step(dt) {
      const subSteps = dt > 1 / 50 ? 2 : 1;
      joltInterface.Step(dt, subSteps);
    },
    getBodyState(id) {
      const b = bodies.get(id);
      if (!b) return null;
      const p = b.GetPosition();
      const q = b.GetRotation();
      const v = b.GetLinearVelocity();
      const w = b.GetAngularVelocity();
      return {
        pos: [p.GetX(), p.GetY(), p.GetZ()],
        rot: quatToEulerDeg(q.GetX(), q.GetY(), q.GetZ(), q.GetW()),
        vel: [v.GetX(), v.GetY(), v.GetZ()],
        angVel: [w.GetX(), w.GetY(), w.GetZ()],
        sleeping: !b.IsActive(),
      };
    },
    setBodyTransform(id, pos, rot) {
      const b = bodies.get(id);
      if (!b) return;
      const q = eulerDegToQuat(rot || [0, 0, 0]);
      bodyInterface.SetPositionAndRotation(
        b.GetID(),
        new Jolt.RVec3(pos[0], pos[1], pos[2]),
        new Jolt.Quat(q.x, q.y, q.z, q.w),
        Jolt.EActivation_Activate
      );
    },
    applyImpulse(id, vec) {
      const b = bodies.get(id);
      if (!b) return;
      bodyInterface.AddImpulse(b.GetID(), new Jolt.Vec3(vec[0], vec[1], vec[2]));
    },
    setVelocity(id, vec) {
      const b = bodies.get(id);
      if (!b) return;
      bodyInterface.SetLinearVelocity(b.GetID(), new Jolt.Vec3(vec[0], vec[1], vec[2]));
    },
    drainContacts() { return []; },
    dispose() {
      for (const b of bodies.values()) {
        bodyInterface.RemoveBody(b.GetID());
        bodyInterface.DestroyBody(b.GetID());
      }
      bodies.clear();
      Jolt.destroy(joltInterface);
    },
  };
}
