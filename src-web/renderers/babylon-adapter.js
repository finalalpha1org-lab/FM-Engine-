// ============================================================================
// FM Engine — Babylon.js Viewport Adapter (src-web/renderers/babylon-adapter.js)
// ============================================================================
import {
  Engine,
  Scene,
  FreeCamera,
  HemisphericLight,
  DirectionalLight,
  MeshBuilder,
  PBRMetallicRoughnessMaterial,
  StandardMaterial,
  TransformNode,
  GizmoManager,
  ShaderMaterial,
  Effect,
  RawTexture,
  Texture,
  Color3,
  Color4,
  Vector3,
  Matrix,
  Quaternion,
} from '@babylonjs/core';

Effect.ShadersStore['fmSkyVertexShader'] = `
precision highp float;
attribute vec3 position;
uniform mat4 world;
uniform mat4 worldViewProjection;
varying vec3 vWorldDir;
void main(void) {
  vWorldDir = position;
  gl_Position = worldViewProjection * vec4(position, 1.0);
}`;

Effect.ShadersStore['fmSkyFragmentShader'] = `
precision highp float;
varying vec3 vWorldDir;
uniform vec3 uZenithColor;
uniform vec3 uHorizonColor;
uniform vec3 uGroundColor;
uniform vec3 uSunDir;
uniform vec3 uSunColor;
uniform float uSunEnergy;
uniform float uRayleigh;
uniform float uMie;
uniform float uMieG;
uniform float uCloudsEnabled;
uniform float uCloudCoverage;
uniform float uCloudDensity;
uniform float uCloudSpeed;
uniform float uTime;
uniform float uIsNight;

float hash21(vec2 p) {
  p = fract(p * vec2(123.34, 456.21));
  p += dot(p, p + 45.32);
  return fract(p.x * p.y);
}
float noise2(vec2 p) {
  vec2 i = floor(p), f = fract(p);
  f = f * f * (3.0 - 2.0 * f);
  float a = hash21(i), b = hash21(i + vec2(1.0, 0.0));
  float c = hash21(i + vec2(0.0, 1.0)), d = hash21(i + vec2(1.0, 1.0));
  return mix(mix(a, b, f.x), mix(c, d, f.x), f.y);
}
float fbm(vec2 p) {
  float v = 0.0, a = 0.5;
  for (int i = 0; i < 4; i++) {
    v += a * noise2(p);
    p = p * 2.04 + vec2(17.1, 31.7);
    a *= 0.5;
  }
  return v;
}

void main(void) {
  vec3 dir = normalize(vWorldDir);
  float up = clamp(dir.y, 0.0, 1.0);
  float down = clamp(-dir.y, 0.0, 1.0);

  vec3 skyCol = mix(uHorizonColor, uZenithColor, pow(up, mix(0.45, 0.85, clamp(uRayleigh * 0.35, 0.0, 1.0))));
  skyCol = mix(skyCol, uGroundColor, pow(down, 0.42));

  vec3 sDir = normalize(uSunDir);
  float mu = max(dot(dir, sDir), 0.0);
  float g = clamp(uMieG, 0.05, 0.96);
  float miePhase = (1.0 - g * g) / max(0.08, pow(1.0 + g * g - 2.0 * g * mu, 1.5));
  float halo = pow(mu, 8.0) * 0.35 + miePhase * clamp(uMie * 20.0, 0.02, 1.8) * 0.08;
  float disc = smoothstep(0.9991, 0.99985, dot(dir, sDir));
  skyCol += uSunColor * (halo * 0.45 + disc * 3.2) * max(0.15, uSunEnergy);

  if (uIsNight > 0.5 && dir.y > 0.04) {
    float st = noise2(dir.xz / (dir.y + 0.25) * 140.0);
    float starMask = smoothstep(0.935, 0.99, st) * smoothstep(0.04, 0.28, dir.y);
    skyCol += vec3(0.78, 0.86, 1.0) * starMask * 1.1;
  }

  if (uCloudsEnabled > 0.5 && dir.y > 0.015) {
    vec2 uv = (dir.xz / (dir.y + 0.18)) * 0.85 + vec2(uTime * uCloudSpeed * 0.025, uTime * uCloudSpeed * 0.011);
    float n = fbm(uv * 2.2);
    float thresh = clamp(1.0 - uCloudCoverage, 0.15, 0.92);
    float alpha = smoothstep(thresh - 0.16, thresh + 0.22, n) * clamp(uCloudDensity, 0.0, 1.0) * smoothstep(0.015, 0.18, dir.y);
    vec3 cloudLit = mix(mix(uZenithColor, uHorizonColor, 0.65), uSunColor * 1.08 + vec3(0.28), clamp(pow(mu, 3.0) * 0.65 + 0.42, 0.0, 1.0));
    skyCol = mix(skyCol, cloudLit, clamp(alpha * 0.9, 0.0, 0.95));
  }

  gl_FragColor = vec4(pow(clamp(skyCol, 0.0, 1.0), vec3(1.0 / 2.2)), 1.0);
}`;

const HELPER_3D_TYPES = new Set([
  'Marker3D', 'SpawnPoint3D', 'Waypoint3D', 'Checkpoint3D', 'RemoteTransform3D', 'VisibleOnScreenNotifier3D',
  'GridMap', 'LODGroup3D', 'CSGCombiner3D', 'Area3D', 'TriggerBox3D', 'BuoyancyVolume3D',
  'ForceField3D', 'CollisionShape3D', 'BoxCollider3D', 'SphereCollider3D', 'CapsuleCollider3D', 'CylinderCollider3D',
  'MeshCollider3D', 'ClothCollider3D', 'Ragdoll3D', 'Joint3D', 'HingeJoint3D', 'SliderJoint3D',
  'SpringJoint3D', 'ConeTwistJoint3D', 'SixDOFJoint3D', 'FixedJoint3D', 'PinJoint3D', 'RayCast3D',
  'ShapeCast3D', 'Camera3D', 'SpringArm3D', 'CameraShake3D', 'DirectionalLight3D', 'PointLight3D',
  'SpotLight3D', 'ReflectionProbe', 'LightmapGI', 'LightmapProbe', 'VoxelGI', 'SDFGINode',
  'FogVolume', 'VolumetricFogNode', 'CloudVolume3D', 'LensFlare3D', 'GPUParticles3D', 'GPUParticlesAttractor3D',
  'GPUParticlesAttractorBox3D', 'GPUParticlesAttractorSphere3D', 'GPUParticlesCollisionBox3D', 'GPUParticlesCollisionSphere3D', 'RibbonTrail3D', 'BeamEffect3D',
  'FluidVolume3D', 'Hair3D', 'OccluderInstance3D', 'Path3D', 'PathFollow3D', 'NavigationRegion3D',
  'NavigationAgent3D', 'NavigationObstacle3D', 'NavigationLink3D', 'Skeleton3D', 'BoneAttachment3D', 'IKSolver3D',
  'IKTarget3D', 'BlendShape3D', 'CharacterRig3D', 'AudioStreamPlayer3D', 'AudioListener3D', 'AudioOcclusion3D',
  'AudioReverbZone3D', 'XROrigin3D', 'XRCamera3D', 'XRController3D', 'XRAnchor3D', 'VisualInstance3D',
  'GeometryInstance3D', 'CSGShape3D', 'Light3D', 'OmniLight3D', 'ReflectionProbe3D', 'CPUParticles3D',
]);

const RAD2DEG = 180 / Math.PI;
const round3 = (v) => Math.round(v * 1000) / 1000;

export class FMBabylonRenderer {
  constructor(canvas, callbacks) {
    this.canvas = canvas;
    this.callbacks = callbacks || {};
    this.engine = new Engine(canvas, true, { preserveDrawingBuffer: false, stencil: false });
    this.scene = new Scene(this.engine);
    this.scene.useRightHandedSystem = true;
    this.scene.clearColor = new Color4(0.11, 0.13, 0.17, 1);

    this.camera = new FreeCamera('fmCam', new Vector3(5, 4, 7), this.scene);
    this.camera.minZ = 0.05;
    this.camera.maxZ = 300;
    this.camera.setTarget(new Vector3(0, 0.8, 0));

    this.hemi = new HemisphericLight('fmHemi', new Vector3(0, 1, 0), this.scene);
    this.hemi.intensity = 0.72;
    this.hemi.diffuse = new Color3(0.75, 0.84, 0.98);
    this.hemi.groundColor = new Color3(0.24, 0.22, 0.20);

    this.keyLight = new DirectionalLight('fmKey', new Vector3(-0.55, -0.8, -0.45), this.scene);
    this.keyLight.intensity = 1.9;
    this.keyLight.diffuse = new Color3(1.0, 0.95, 0.86);

    const gridLines = [];
    for (let i = -10; i <= 10; i++) {
      gridLines.push([new Vector3(i, 0.002, -10), new Vector3(i, 0.002, 10)]);
      gridLines.push([new Vector3(-10, 0.002, i), new Vector3(10, 0.002, i)]);
    }
    this.grid = MeshBuilder.CreateLineSystem('fmGrid', { lines: gridLines }, this.scene);
    this.grid.color = new Color3(0.28, 0.34, 0.44);

    // Interactive GizmoManager for Move / Rotate / Scale
    this.gizmoManager = new GizmoManager(this.scene);
    this.gizmoManager.usePointerToAttachGizmos = false;
    this.gizmoManager.clearGizmoOnEmptyPointerEvent = false;
    this.gizmoManager.positionGizmoEnabled = false;
    this.gizmoManager.rotationGizmoEnabled = false;
    this.gizmoManager.scaleGizmoEnabled = false;
    this.gizmoManager.boundingBoxGizmoEnabled = false;
    this.isDragging = false;
    this.selectedMeta = null;
    this.dragStart = null;
    this._wiredGizmos = new Set();

    // User-customizable SkyDome + Clouds shader mesh
    this.skyMat = new ShaderMaterial('fmSkyMat', this.scene, { vertex: 'fmSky', fragment: 'fmSky' }, {
      attributes: ['position'],
      uniforms: [
        'world', 'worldViewProjection',
        'uZenithColor', 'uHorizonColor', 'uGroundColor', 'uSunDir', 'uSunColor',
        'uSunEnergy', 'uRayleigh', 'uMie', 'uMieG', 'uCloudsEnabled', 'uCloudCoverage',
        'uCloudDensity', 'uCloudSpeed', 'uTime', 'uIsNight',
      ],
      needAlphaBlending: false,
    });
    this.skyMat.backFaceCulling = false;
    this.skyMat.disableDepthWrite = true;
    this.skyDome = MeshBuilder.CreateSphere('fmSkyDome', { diameter: 240, segments: 24 }, this.scene);
    this.skyDome.material = this.skyMat;
    this.skyDome.infiniteDistance = true;
    this.skyDome.isPickable = false;
    this.skyDome.renderingGroupId = 0;
    this.skyDome.setEnabled(false);

    this.nodeMeshes = new Map();
    this.matTexCache = new Map();
    this._mat = new Matrix();
    this._pos = new Vector3();
    this._rot = new Quaternion();
    this._scl = new Vector3();
    this.stats = { draws: 0, triangles: 0, lines: 0, glDraws: 0, words: 0 };
  }

  _extractMeshTransform(mesh) {
    const euler = mesh.rotationQuaternion ? mesh.rotationQuaternion.toEulerAngles() : mesh.rotation;
    return {
      position: [round3(mesh.position.x), round3(mesh.position.y), round3(mesh.position.z)],
      rotation: [round3(euler.x * RAD2DEG), round3(euler.y * RAD2DEG), round3(euler.z * RAD2DEG)],
      scale: [round3(mesh.scaling.x), round3(mesh.scaling.y), round3(mesh.scaling.z)],
    };
  }

  _wireGizmo(name, gizmo) {
    if (!gizmo || this._wiredGizmos.has(name)) return;
    this._wiredGizmos.add(name);
    gizmo.onDragStartObservable.add(() => {
      this.isDragging = true;
      if (this.selectedMeta && this.selectedMeta.mesh) {
        this.dragStart = this._extractMeshTransform(this.selectedMeta.mesh);
      }
    });
    gizmo.onDragObservable.add(() => {
      if (!this.selectedMeta || !this.selectedMeta.mesh) return;
      if (this.callbacks.onTransformLive) {
        this.callbacks.onTransformLive(this.selectedMeta.id, this._extractMeshTransform(this.selectedMeta.mesh));
      }
    });
    gizmo.onDragEndObservable.add(() => {
      this.isDragging = false;
      if (!this.selectedMeta || !this.selectedMeta.mesh) return;
      if (this.callbacks.onTransformCommit) {
        this.callbacks.onTransformCommit(this.selectedMeta.id, this._extractMeshTransform(this.selectedMeta.mesh), this.dragStart);
      }
      this.dragStart = null;
    });
  }

  isGizmoDragging() {
    return this.isDragging;
  }

  isGizmoHit() {
    return this.isDragging;
  }

  _buildMesh(kind, id) {
    switch (kind) {
      case 'sphere': return MeshBuilder.CreateSphere('n' + id, { diameter: 1, segments: 20 }, this.scene);
      case 'quadsphere': return MeshBuilder.CreateIcoSphere('n' + id, { radius: 0.5, subdivisions: 3 }, this.scene);
      case 'cylinder': return MeshBuilder.CreateCylinder('n' + id, { height: 1, diameter: 1, tessellation: 24 }, this.scene);
      case 'cone': return MeshBuilder.CreateCylinder('n' + id, { height: 1, diameterTop: 0, diameterBottom: 1, tessellation: 28 }, this.scene);
      case 'pyramid': return MeshBuilder.CreateCylinder('n' + id, { height: 1, diameterTop: 0, diameterBottom: 1.414, tessellation: 4 }, this.scene);
      case 'capsule': return MeshBuilder.CreateCapsule('n' + id, { height: 1, radius: 0.32, tessellation: 24 }, this.scene);
      case 'plane': return MeshBuilder.CreateGround('n' + id, { width: 1, height: 1 }, this.scene);
      case 'torus': return MeshBuilder.CreateTorus('n' + id, { diameter: 0.84, thickness: 0.32, tessellation: 28 }, this.scene);
      case 'quad': return MeshBuilder.CreatePlane('n' + id, { size: 1, sideOrientation: 2 }, this.scene);
      case 'triangle': return MeshBuilder.CreateDisc('n' + id, { radius: 0.55, tessellation: 3, sideOrientation: 2 }, this.scene);
      case 'circle': return MeshBuilder.CreateDisc('n' + id, { radius: 0.5, tessellation: 32, sideOrientation: 2 }, this.scene);
      case 'polygon': return MeshBuilder.CreateDisc('n' + id, { radius: 0.5, tessellation: 6, sideOrientation: 2 }, this.scene);
      case 'diamond': return MeshBuilder.CreateDisc('n' + id, { radius: 0.5, tessellation: 4, sideOrientation: 2 }, this.scene);
      case 'star': return MeshBuilder.CreateDisc('n' + id, { radius: 0.5, tessellation: 5, sideOrientation: 2 }, this.scene);
      case 'box':
      default: return MeshBuilder.CreateBox('n' + id, { size: 1 }, this.scene);
    }
  }

  _buildCameraGizmo(id) {
    const root = new TransformNode('camG' + id, this.scene);
    root.rotationQuaternion = new Quaternion();

    const bodyMat = new StandardMaterial('cmBody' + id, this.scene);
    bodyMat.diffuseColor = new Color3(0.61, 0.45, 0.81);
    bodyMat.emissiveColor = new Color3(0.16, 0.10, 0.26);
    bodyMat.alpha = 0.94;

    const body = MeshBuilder.CreateBox('camB' + id, { width: 0.64, height: 0.44, depth: 0.62 }, this.scene);
    body.material = bodyMat;
    body.parent = root;

    const lensMat = new StandardMaterial('cmLens' + id, this.scene);
    lensMat.diffuseColor = new Color3(0.16, 0.14, 0.22);
    lensMat.emissiveColor = new Color3(0.08, 0.06, 0.12);
    const lens = MeshBuilder.CreateCylinder('camL' + id, { height: 0.36, diameterTop: 0.48, diameterBottom: 0.32, tessellation: 16 }, this.scene);
    lens.rotation.x = -Math.PI / 2;
    lens.position.z = -0.46;
    lens.material = lensMat;
    lens.parent = root;

    const glassMat = new StandardMaterial('cmGlass' + id, this.scene);
    glassMat.disableLighting = true;
    glassMat.emissiveColor = new Color3(0.50, 0.85, 1.0);
    const glass = MeshBuilder.CreateDisc('camGl' + id, { radius: 0.18, tessellation: 18, sideOrientation: 2 }, this.scene);
    glass.position.z = -0.645;
    glass.material = glassMat;
    glass.parent = root;

    for (const [ri, rz] of [[1, -0.14], [2, 0.18]]) {
      const reel = MeshBuilder.CreateCylinder('camR' + id + '_' + ri, { height: 0.16, diameter: 0.30, tessellation: 14 }, this.scene);
      reel.rotation.z = Math.PI / 2;
      reel.position.set(0, 0.34, rz);
      reel.material = bodyMat;
      reel.parent = root;
    }

    const d = 1.65, hw = 0.78, hh = 0.48;
    const lines = MeshBuilder.CreateLineSystem('camF' + id, {
      lines: [
        [new Vector3(0, 0, -0.32), new Vector3(-hw, hh, -d)],
        [new Vector3(0, 0, -0.32), new Vector3(hw, hh, -d)],
        [new Vector3(0, 0, -0.32), new Vector3(hw, -hh, -d)],
        [new Vector3(0, 0, -0.32), new Vector3(-hw, -hh, -d)],
        [new Vector3(-hw, hh, -d), new Vector3(hw, hh, -d), new Vector3(hw, -hh, -d), new Vector3(-hw, -hh, -d), new Vector3(-hw, hh, -d)],
        [new Vector3(-0.24, hh + 0.08, -d), new Vector3(0.24, hh + 0.08, -d), new Vector3(0, hh + 0.36, -d), new Vector3(-0.24, hh + 0.08, -d)],
      ],
    }, this.scene);
    lines.color = new Color3(0.91, 0.82, 1.0);
    lines.parent = root;

    return { root, mat: bodyMat, lineMesh: lines, isGizmo: true, isLight: false, disposables: [root, body, lens, glass, lines, bodyMat, lensMat, glassMat] };
  }

  _buildDirectionalLightGizmo(id, colorArr) {
    const root = new TransformNode('dirLG' + id, this.scene);
    root.rotationQuaternion = new Quaternion();
    const col = new Color3(colorArr ? colorArr[0] : 1, colorArr ? colorArr[1] : 0.92, colorArr ? colorArr[2] : 0.55);

    const mat = new StandardMaterial('dlM' + id, this.scene);
    mat.disableLighting = true;
    mat.emissiveColor = col;

    const core = MeshBuilder.CreateSphere('dlC' + id, { diameter: 0.44, segments: 12 }, this.scene);
    core.material = mat;
    core.parent = root;

    const ring = MeshBuilder.CreateTorus('dlR' + id, { diameter: 0.84, thickness: 0.06, tessellation: 24 }, this.scene);
    ring.rotation.x = Math.PI / 2;
    ring.material = mat;
    ring.parent = root;

    const extras = [];
    for (let i = 0; i < 8; i++) {
      const a = (i / 8) * Math.PI * 2;
      const sp = MeshBuilder.CreateCylinder('dlS' + id + '_' + i, { height: 0.24, diameterTop: 0, diameterBottom: 0.11, tessellation: 6 }, this.scene);
      sp.position.set(Math.cos(a) * 0.58, Math.sin(a) * 0.58, 0);
      sp.rotation.z = a - Math.PI / 2;
      sp.material = mat;
      sp.parent = root;
      extras.push(sp);
    }

    const shaft = MeshBuilder.CreateCylinder('dlSh' + id, { height: 1.35, diameter: 0.05, tessellation: 8 }, this.scene);
    shaft.rotation.x = Math.PI / 2;
    shaft.position.z = 0.85;
    shaft.material = mat;
    shaft.parent = root;

    const head = MeshBuilder.CreateCylinder('dlH' + id, { height: 0.28, diameterTop: 0, diameterBottom: 0.22, tessellation: 10 }, this.scene);
    head.rotation.x = Math.PI / 2;
    head.position.z = 1.62;
    head.material = mat;
    head.parent = root;

    const rayLines = [];
    for (const [ox, oy] of [[0.30, 0], [-0.30, 0], [0, 0.30], [0, -0.30]]) {
      rayLines.push([new Vector3(ox, oy, 0.15), new Vector3(ox, oy, 1.25)]);
      rayLines.push([new Vector3(ox, oy, 1.25), new Vector3(ox + 0.06, oy, 1.08)]);
      rayLines.push([new Vector3(ox, oy, 1.25), new Vector3(ox - 0.06, oy, 1.08)]);
    }
    const rays = MeshBuilder.CreateLineSystem('dlRL' + id, { lines: rayLines }, this.scene);
    rays.color = col;
    rays.parent = root;

    return { root, mat, lineMesh: rays, isGizmo: true, isLight: true, disposables: [root, core, ring, shaft, head, rays, mat, ...extras] };
  }

  _buildPointLightGizmo(id, colorArr) {
    const root = new TransformNode('ptLG' + id, this.scene);
    root.rotationQuaternion = new Quaternion();
    const col = new Color3(colorArr ? colorArr[0] : 1, colorArr ? colorArr[1] : 0.88, colorArr ? colorArr[2] : 0.55);

    const mat = new StandardMaterial('plM' + id, this.scene);
    mat.disableLighting = true;
    mat.emissiveColor = col;

    const bulb = MeshBuilder.CreateSphere('plB' + id, { diameter: 0.36, segments: 12 }, this.scene);
    bulb.material = mat;
    bulb.parent = root;

    const mkRing = (axis) => {
      const pts = [];
      for (let i = 0; i <= 24; i++) {
        const a = (i / 24) * Math.PI * 2;
        const c = Math.cos(a) * 0.52, s = Math.sin(a) * 0.52;
        pts.push(axis === 0 ? new Vector3(c, s, 0) : axis === 1 ? new Vector3(c, 0, s) : new Vector3(0, c, s));
      }
      return pts;
    };
    const rings = MeshBuilder.CreateLineSystem('plR' + id, { lines: [mkRing(0), mkRing(1), mkRing(2)] }, this.scene);
    rings.color = col;
    rings.parent = root;

    return { root, mat, lineMesh: rings, isGizmo: true, isLight: true, disposables: [root, bulb, rings, mat] };
  }

  _buildSpotLightGizmo(id, colorArr) {
    const root = new TransformNode('spLG' + id, this.scene);
    root.rotationQuaternion = new Quaternion();
    const col = new Color3(colorArr ? colorArr[0] : 1, colorArr ? colorArr[1] : 0.92, colorArr ? colorArr[2] : 0.65);

    const mat = new StandardMaterial('spM' + id, this.scene);
    mat.disableLighting = true;
    mat.emissiveColor = col;

    const lamp = MeshBuilder.CreateCylinder('spC' + id, { height: 0.34, diameterTop: 0.28, diameterBottom: 0.48, tessellation: 16 }, this.scene);
    lamp.rotation.x = Math.PI / 2;
    lamp.material = mat;
    lamp.parent = root;

    const ringPts = [];
    const lines = [];
    const d = 1.65, R = 0.76;
    for (let i = 0; i <= 20; i++) {
      const a = (i / 20) * Math.PI * 2;
      ringPts.push(new Vector3(Math.cos(a) * R, Math.sin(a) * R, -d));
      if (i % 5 === 0 && i < 20) lines.push([new Vector3(0, 0, -0.15), new Vector3(Math.cos(a) * R, Math.sin(a) * R, -d)]);
    }
    lines.push(ringPts);
    const cone = MeshBuilder.CreateLineSystem('spL' + id, { lines }, this.scene);
    cone.color = col;
    cone.parent = root;

    return { root, mat, lineMesh: cone, isGizmo: true, isLight: true, disposables: [root, lamp, cone, mat] };
  }

  _disposeEntry(entry) {
    if (entry.disposables) {
      for (const d of entry.disposables) {
        try { if (d && !d.isDisposed?.()) d.dispose(); } catch (_) { /* ignore */ }
      }
    } else {
      try { entry.mesh.dispose(); } catch (_) { /* ignore */ }
      try { entry.mat.dispose(); } catch (_) { /* ignore */ }
    }
  }

  fit() {
    const w = Math.max(1, this.canvas.clientWidth);
    const h = Math.max(1, this.canvas.clientHeight);
    if (this.canvas.width !== w || this.canvas.height !== h) {
      this.engine.resize();
    }
    return { w: this.canvas.width, h: this.canvas.height, dpr: 1 };
  }

  _disposeTexSet(set) {
    if (!set) return;
    [set.base, set.normal, set.mr].forEach((t) => {
      try { if (t) t.dispose(); } catch (_) { /* ignore */ }
    });
  }

  _getMaterialTexSet(matDef) {
    const helpers = window.FMEnvMatHelpers;
    if (!matDef || !helpers) return null;
    const prev = this.matTexCache.get(matDef.id) || null;
    const plan = helpers.viewportMaterialMaps(matDef, prev, performance.now());
    if (!plan) return prev && prev.base ? prev : null;
    if (prev) this._disposeTexSet(prev);
    const maps = plan.maps;
    if (!maps) { this.matTexCache.set(matDef.id, plan); return null; }
    const n = maps.size * maps.size;
    const mrData = new Uint8Array(n * 4);
    for (let i = 0; i < n; i++) {
      const p = i * 4;
      mrData[p] = maps.ao[p];            // R: AO
      mrData[p + 1] = maps.roughness[p]; // G: Roughness
      mrData[p + 2] = maps.metallic[p];  // B: Metallic
      mrData[p + 3] = 255;
    }
    const rep = plan.engine ? 1 : Math.max(0.1, Number(matDef.uvScale || 1));
    const mk = (buf) => {
      const t = RawTexture.CreateRGBATexture(buf, maps.size, maps.size, this.scene, true, false, Texture.TRILINEAR_SAMPLINGMODE);
      t.wrapU = Texture.WRAP_ADDRESSMODE;
      t.wrapV = Texture.WRAP_ADDRESSMODE;
      t.uScale = rep;
      t.vScale = rep;
      return t;
    };
    const set = Object.assign(plan, {
      key: matDef.id + '@' + plan.version + (plan.full ? '' : ':draft'),
      base: mk(maps.albedo),
      normal: mk(maps.normal),
      mr: mk(mrData),
    });
    delete set.maps;
    this.matTexCache.set(matDef.id, set);
    return set;
  }

  drawScene(rs) {
    const cc = rs.clearColor || [0.11, 0.13, 0.17];
    const env = rs.env;
    const gi = (env && env.gi) || { skyFill: [0.30, 0.33, 0.40], groundFill: [0.16, 0.15, 0.14], totalIndirectEnergy: 0.35 };
    this.hemi.diffuse.set(gi.skyFill[0] * 1.4, gi.skyFill[1] * 1.4, gi.skyFill[2] * 1.4);
    this.hemi.groundColor.set(gi.groundFill[0], gi.groundFill[1], gi.groundFill[2]);
    this.hemi.intensity = Math.max(0.32, 0.62 + (gi.totalIndirectEnergy || 0) * 0.55);

    if (this.scene.imageProcessingConfiguration) {
      const ipc = this.scene.imageProcessingConfiguration;
      ipc.toneMappingEnabled = !env || env.tonemap !== 'linear';
      ipc.exposure = Math.max(0.2, Math.min(3.0, Number(env && env.enabled ? (env.exposure ?? 1.08) : 1.08)));
      const vig = env && env.enabled ? Number(env.vignette || 0) : 0;
      ipc.vignetteEnabled = vig > 0.01;
      ipc.vignetteWeight = vig * 3.0;
    }

    const useSky = !!(env && env.enabled && env.skyEnabled && env.skyPreset !== 'studio');
    this.skyDome.setEnabled(useSky);
    if (useSky) {
      const helpers = window.FMEnvMatHelpers;
      const sd = helpers ? helpers.sunDirectionFromAngles(env.sunElevation, env.sunAzimuth) : [0.45, 0.7, 0.5];
      const z = env.zenithColor || [0.18, 0.42, 0.78];
      const h = env.horizonColor || [0.68, 0.84, 0.96];
      const g = env.groundColor || [0.22, 0.24, 0.28];
      const sc = env.sunColor || [1.0, 0.95, 0.84];
      this.skyMat.setColor3('uZenithColor', new Color3(z[0], z[1], z[2]));
      this.skyMat.setColor3('uHorizonColor', new Color3(h[0], h[1], h[2]));
      this.skyMat.setColor3('uGroundColor', new Color3(g[0], g[1], g[2]));
      this.skyMat.setVector3('uSunDir', new Vector3(sd[0], sd[1], sd[2]));
      this.skyMat.setColor3('uSunColor', new Color3(sc[0], sc[1], sc[2]));
      this.skyMat.setFloat('uSunEnergy', env.sunEnergy ?? 1.6);
      this.skyMat.setFloat('uRayleigh', env.rayleigh ?? 1.6);
      this.skyMat.setFloat('uMie', env.mie ?? 0.008);
      this.skyMat.setFloat('uMieG', env.mieG ?? 0.82);
      this.skyMat.setFloat('uCloudsEnabled', env.cloudsEnabled ? 1.0 : 0.0);
      this.skyMat.setFloat('uCloudCoverage', env.cloudCoverage ?? 0.42);
      this.skyMat.setFloat('uCloudDensity', env.cloudDensity ?? 0.65);
      this.skyMat.setFloat('uCloudSpeed', env.cloudSpeed ?? 1.0);
      this.skyMat.setFloat('uTime', rs.timeSec || 0);
      this.skyMat.setFloat('uIsNight', env.skyPreset === 'night' ? 1.0 : 0.0);
      this.scene.clearColor.set(h[0], h[1], h[2], 1);
    } else {
      this.scene.clearColor.set(cc[0], cc[1], cc[2], 1);
    }

    const fd = env && env.enabled ? Number(env.fogDensity || 0) : 0;
    if (fd > 0.0001) {
      const fc = env.fogColor || [0.55, 0.65, 0.78];
      this.scene.fogMode = Scene.FOGMODE_EXP2;
      this.scene.fogDensity = fd;
      this.scene.fogColor.set(fc[0], fc[1], fc[2]);
    } else {
      this.scene.fogMode = Scene.FOGMODE_NONE;
    }

    this.grid.setEnabled(!!rs.showGrid && rs.mode !== 'game');
    this.grid.rotation.x = 0;

    if (rs.light) {
      const d = rs.light.dir;
      this.keyLight.direction.set(-d[0], -d[1], -d[2]);
      this.keyLight.diffuse.set(rs.light.color[0], rs.light.color[1], rs.light.color[2]);
      this.keyLight.intensity = Math.max(0.25, rs.light.energy * 1.2);
    }

    const aspect = Math.max(1, this.canvas.width) / Math.max(1, this.canvas.height);
    if (rs.camera.ortho) {
      this.camera.mode = 1;
      const hs = Math.max(1, rs.camera.dist * 0.45);
      this.camera.orthoLeft = -hs * aspect;
      this.camera.orthoRight = hs * aspect;
      this.camera.orthoTop = hs;
      this.camera.orthoBottom = -hs;
    } else {
      this.camera.mode = 0;
      this.camera.fov = (rs.camera.fov || 55) * (Math.PI / 180);
    }
    this.camera.position.set(rs.camera.eye[0], rs.camera.eye[1], rs.camera.eye[2]);
    this.camera.setTarget(new Vector3(rs.camera.target[0], rs.camera.target[1], rs.camera.target[2]));

    const matById = new Map();
    if (Array.isArray(rs.materials)) for (const m of rs.materials) matById.set(m.id, m);

    const seen = new Set();
    let tris = 0;
    let selMesh = null;
    let selId = 0;
    for (const n of rs.nodes) {
      const hasMesh = !!(n.mesh || n.gltfPath);
      if (rs.mode === 'game' && !hasMesh) continue;
      const isHelper = !hasMesh && (HELPER_3D_TYPES.has(n.type) || n.selected);
      if (!hasMesh && !isHelper) continue;
      seen.add(n.id);
      const kind = hasMesh ? (n.mesh || 'box') : ('proxy:' + n.type);
      let entry = this.nodeMeshes.get(n.id);
      if (!entry || entry.kind !== kind) {
        if (entry) this._disposeEntry(entry);
        if (!hasMesh) {
          if (n.type === 'Camera3D' || n.type === 'XRCamera3D') {
            const gz = this._buildCameraGizmo(n.id);
            entry = { mesh: gz.root, mat: gz.mat, lineMesh: gz.lineMesh, kind, isGizmo: true, isLight: false, disposables: gz.disposables };
          } else if (n.type === 'DirectionalLight3D') {
            const gz = this._buildDirectionalLightGizmo(n.id, n.color);
            entry = { mesh: gz.root, mat: gz.mat, lineMesh: gz.lineMesh, kind, isGizmo: true, isLight: true, disposables: gz.disposables };
          } else if (n.type === 'PointLight3D' || n.type === 'OmniLight3D') {
            const gz = this._buildPointLightGizmo(n.id, n.color);
            entry = { mesh: gz.root, mat: gz.mat, lineMesh: gz.lineMesh, kind, isGizmo: true, isLight: true, disposables: gz.disposables };
          } else if (n.type === 'SpotLight3D') {
            const gz = this._buildSpotLightGizmo(n.id, n.color);
            entry = { mesh: gz.root, mat: gz.mat, lineMesh: gz.lineMesh, kind, isGizmo: true, isLight: true, disposables: gz.disposables };
          } else {
            const mesh = MeshBuilder.CreatePolyhedron('hp' + n.id, { type: 1, size: 0.28 }, this.scene);
            const mat = new StandardMaterial('hpm' + n.id, this.scene);
            mat.wireframe = true;
            mat.disableLighting = true;
            mat.emissiveColor = new Color3(0.45, 0.72, 0.94);
            mesh.material = mat;
            mesh.rotationQuaternion = new Quaternion();
            entry = { mesh, mat, kind, isGizmo: true, isLight: false, disposables: [mesh, mat] };
          }
        } else {
          const mesh = this._buildMesh(kind, n.id);
          const mat = new PBRMetallicRoughnessMaterial('m' + n.id, this.scene);
          mat.metallic = kind === 'torus' ? 0.45 : 0.1;
          mat.roughness = n.type === 'StaticBody3D' ? 0.85 : 0.4;
          mesh.material = mat;
          mesh.rotationQuaternion = new Quaternion();
          entry = { mesh, mat, kind, isGizmo: false };
        }
        this.nodeMeshes.set(n.id, entry);
      }

      if (!(this.isDragging && this.selectedMeta && this.selectedMeta.id === n.id)) {
        Matrix.FromArrayToRef(n.matrix, 0, this._mat);
        this._mat.decompose(this._scl, this._rot, this._pos);
        entry.mesh.position.copyFrom(this._pos);
        entry.mesh.rotationQuaternion.copyFrom(this._rot);
        entry.mesh.scaling.copyFrom(this._scl);
      }
      if (entry.isGizmo) {
        if (entry.isLight && n.color) {
          entry.mat.emissiveColor.set(n.color[0], n.color[1], n.color[2]);
          if (entry.lineMesh) entry.lineMesh.color.set(n.color[0], n.color[1], n.color[2]);
        } else if (entry.lineMesh) {
          if (n.selected) {
            entry.mat.diffuseColor.set(1.0, 0.72, 0.30);
            entry.lineMesh.color.set(1.0, 0.72, 0.30);
          } else {
            entry.mat.diffuseColor.set(0.61, 0.45, 0.81);
            entry.lineMesh.color.set(0.91, 0.82, 1.0);
          }
        }
      } else {
        const matDef = n.materialId ? matById.get(n.materialId) : null;
        const texSet = matDef ? this._getMaterialTexSet(matDef) : null;
        if (texSet) {
          if (entry.matKey !== texSet.key) {
            entry.mat.baseTexture = texSet.base;
            entry.mat.normalTexture = texSet.normal;
            entry.mat.metallicRoughnessTexture = texSet.mr;
            entry.mat.occlusionTexture = texSet.mr;
            entry.mat.metallic = 1.0;
            entry.mat.roughness = 1.0;
            entry.matKey = texSet.key;
          }
          entry.mat.normalTexture.level = Number(matDef.normalStrength ?? 1.0);
          entry.mat.occlusionStrength = Number(matDef.aoStrength ?? 1.0);
          entry.mat.baseColor.set(
            Math.min(1, n.color[0] * 0.25 + 0.78),
            Math.min(1, n.color[1] * 0.25 + 0.78),
            Math.min(1, n.color[2] * 0.25 + 0.78)
          );
          const em = matDef.emissive || [0, 0, 0];
          const ee = Number(matDef.emissiveEnergy || 0);
          entry.mat.emissiveColor.set(
            Math.max(n.selected && rs.mode !== 'game' ? 0.22 : 0, em[0] * ee),
            Math.max(n.selected && rs.mode !== 'game' ? 0.12 : 0, em[1] * ee),
            Math.max(n.selected && rs.mode !== 'game' ? 0.03 : 0, em[2] * ee)
          );
        } else {
          if (entry.matKey) {
            entry.mat.baseTexture = null;
            entry.mat.normalTexture = null;
            entry.mat.metallicRoughnessTexture = null;
            entry.mat.occlusionTexture = null;
            entry.mat.metallic = entry.kind === 'torus' ? 0.45 : 0.1;
            entry.mat.roughness = n.type === 'StaticBody3D' ? 0.85 : 0.4;
            entry.matKey = null;
          }
          entry.mat.baseColor.set(n.color[0], n.color[1], n.color[2]);
          entry.mat.emissiveColor.set(n.selected && rs.mode !== 'game' ? 0.22 : 0, n.selected && rs.mode !== 'game' ? 0.12 : 0, n.selected && rs.mode !== 'game' ? 0.03 : 0);
        }
        tris += (entry.mesh.getTotalIndices() || 0) / 3;
      }
      if (n.selected) { selMesh = entry.mesh; selId = n.id; }
    }

    for (const [id, entry] of this.nodeMeshes.entries()) {
      if (!seen.has(id)) {
        this._disposeEntry(entry);
        this.nodeMeshes.delete(id);
      }
    }

    const tool = rs.tool || 'move';
    if (selMesh && rs.mode !== 'game' && (tool === 'move' || tool === 'rotate' || tool === 'scale')) {
      this.selectedMeta = { id: selId, mesh: selMesh };
      this.gizmoManager.positionGizmoEnabled = tool === 'move';
      this.gizmoManager.rotationGizmoEnabled = tool === 'rotate';
      this.gizmoManager.scaleGizmoEnabled = tool === 'scale';
      this.gizmoManager.attachToNode(selMesh);
      this._wireGizmo('pos', this.gizmoManager.gizmos.positionGizmo);
      this._wireGizmo('rot', this.gizmoManager.gizmos.rotationGizmo);
      this._wireGizmo('scl', this.gizmoManager.gizmos.scaleGizmo);
    } else {
      this.selectedMeta = null;
      this.gizmoManager.attachToNode(null);
      this.gizmoManager.positionGizmoEnabled = false;
      this.gizmoManager.rotationGizmoEnabled = false;
      this.gizmoManager.scaleGizmoEnabled = false;
    }

    this.scene.render();
    const envLabel = env && env.enabled ? (env.skyPreset + ' + ' + env.giMode) : 'Studio';
    this.stats = {
      draws: rs.nodes.length,
      triangles: Math.round(tris),
      lines: 42,
      glDraws: rs.nodes.length,
      words: 0,
      backend: 'Babylon.js (' + envLabel + ')',
    };
  }

  dispose() {
    this.gizmoManager.dispose();
    for (const entry of this.nodeMeshes.values()) this._disposeEntry(entry);
    this.nodeMeshes.clear();
    for (const v of this.matTexCache.values()) this._disposeTexSet(v);
    this.matTexCache.clear();
    if (this.skyDome) this.skyDome.dispose();
    if (this.skyMat) this.skyMat.dispose();
    this.scene.dispose();
    this.engine.dispose();
  }
}
