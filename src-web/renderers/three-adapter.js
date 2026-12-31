// ============================================================================
// FM Engine — Three.js PBR Viewport Adapter (src-web/renderers/three-adapter.js)
// ============================================================================
import * as THREE from 'three';
import { RoomEnvironment } from 'three/examples/jsm/environments/RoomEnvironment.js';
import { GLTFLoader } from 'three/examples/jsm/loaders/GLTFLoader.js';
import { TransformControls } from 'three/examples/jsm/controls/TransformControls.js';
import { EffectComposer } from 'three/examples/jsm/postprocessing/EffectComposer.js';
import { RenderPass } from 'three/examples/jsm/postprocessing/RenderPass.js';
import { UnrealBloomPass } from 'three/examples/jsm/postprocessing/UnrealBloomPass.js';
import { OutputPass } from 'three/examples/jsm/postprocessing/OutputPass.js';

const FM_SKY_VS = `
varying vec3 vWorldDir;
void main() {
  vec4 wp = modelMatrix * vec4(position, 1.0);
  vWorldDir = position;
  gl_Position = projectionMatrix * viewMatrix * wp;
}`;

const FM_SKY_FS = `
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

void main() {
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

  gl_FragColor = vec4(max(skyCol, vec3(0.0)), 1.0);
  #include <colorspace_fragment>
}`;

function detectSoftwareGl(gl) {
  try {
    const ext = gl.getExtension('WEBGL_debug_renderer_info');
    if (!ext) return false;
    const renderer = String(gl.getParameter(ext.UNMASKED_RENDERER_WEBGL) || '').toLowerCase();
    return renderer.includes('swiftshader') || renderer.includes('llvmpipe') || renderer.includes('software');
  } catch (_) {
    return false;
  }
}

const TOOL_TO_MODE = {
  move: 'translate',
  rotate: 'rotate',
  scale: 'scale',
};

const RAD2DEG = 180 / Math.PI;
const round3 = (v) => Math.round(v * 1000) / 1000;

const FM_HELPER_3D = new Set([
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
  'RootMotionView', 'LightmapperNode', 'AudioStreamPolyphonic3D', 'AudioStreamInteractive3D', 'CollisionObject3D', 'PhysicsBody3D',
  'CollisionPolygon3D', 'WorldBoundaryShape3D', 'SeparationRayShape3D', 'ConvexPolygonShape3D', 'ConcavePolygonShape3D', 'HeightMapShape3D',
  'PhysicalBone3D', 'PhysicalBoneSimulator3D', 'Generic6DOFJoint3D', 'SkeletonModifier3D', 'SkeletonIK3D', 'LookAtModifier3D',
  'RetargetModifier3D', 'SpringBoneSimulator3D', 'AimModifier3D', 'ConvertTransformModifier3D', 'CopyTransformModifier3D', 'GPUParticlesCollision3D',
  'GPUParticlesCollisionHeightField3D', 'GPUParticlesCollisionSDF3D', 'GPUParticlesAttractorVectorField3D', 'OpenXRHand', 'OpenXRFaceTracker', 'OpenXRVisibilityMask',
  'XRHandModifier3D', 'XRFaceModifier3D', 'XRBodyModifier3D', 'XRNode3D',
]);

export class FMThreeRenderer {
  constructor(canvas, getFileBytes, callbacks) {
    this.canvas = canvas;
    this.getFileBytes = getFileBytes || (() => null);
    this.callbacks = callbacks || {};
    this.renderer = new THREE.WebGLRenderer({ canvas, antialias: true, alpha: false, powerPreference: 'high-performance' });
    this.isSoftwareGl = detectSoftwareGl(this.renderer.getContext());
    this.renderer.setPixelRatio(Math.min(window.devicePixelRatio || 1, this.isSoftwareGl ? 1 : 2));
    this.renderer.outputColorSpace = THREE.SRGBColorSpace;
    this.renderer.toneMapping = THREE.ACESFilmicToneMapping;
    this.renderer.toneMappingExposure = 1.08;
    this.renderer.shadowMap.enabled = !this.isSoftwareGl;
    this.renderer.shadowMap.type = THREE.PCFSoftShadowMap;

    this.scene = new THREE.Scene();
    this.scene.background = new THREE.Color(0.11, 0.13, 0.17);
    this._fog = null;

    // User-customizable atmospheric Sky Dome + Volumetric FBM Clouds (driven by rs.env)
    const skyMat = new THREE.ShaderMaterial({
      vertexShader: FM_SKY_VS,
      fragmentShader: FM_SKY_FS,
      side: THREE.BackSide,
      depthWrite: false,
      depthTest: true,
      uniforms: {
        uZenithColor: { value: new THREE.Color(0.18, 0.42, 0.78) },
        uHorizonColor: { value: new THREE.Color(0.68, 0.84, 0.96) },
        uGroundColor: { value: new THREE.Color(0.22, 0.24, 0.28) },
        uSunDir: { value: new THREE.Vector3(0.45, 0.7, 0.5) },
        uSunColor: { value: new THREE.Color(1.0, 0.95, 0.84) },
        uSunEnergy: { value: 1.6 },
        uRayleigh: { value: 1.6 },
        uMie: { value: 0.008 },
        uMieG: { value: 0.82 },
        uCloudsEnabled: { value: 0.0 },
        uCloudCoverage: { value: 0.42 },
        uCloudDensity: { value: 0.65 },
        uCloudSpeed: { value: 1.0 },
        uTime: { value: 0.0 },
        uIsNight: { value: 0.0 },
      },
    });
    this.sky = new THREE.Mesh(new THREE.SphereGeometry(240, 32, 20), skyMat);
    this.sky.frustumCulled = false;
    this.sky.renderOrder = -100;
    this.sky.visible = false;
    this.scene.add(this.sky);
    this._sunVec = new THREE.Vector3();
    this.matTexCache = new Map();

    // Procedural studio IBL environment (no external HDR required)
    const pmrem = new THREE.PMREMGenerator(this.renderer);
    this.envRT = pmrem.fromScene(new RoomEnvironment(), 0.04);
    this.scene.environment = this.envRT.texture;
    pmrem.dispose();

    // 3-point warm key + cool sky/ground fill + subtle rim
    this.hemi = new THREE.HemisphereLight(0xaec8f2, 0x3b3630, 0.65);
    this.scene.add(this.hemi);

    this.keyLight = new THREE.DirectionalLight(0xfff3dc, 1.85);
    this.keyLight.position.set(6, 10, 5);
    if (!this.isSoftwareGl) {
      this.keyLight.castShadow = true;
      this.keyLight.shadow.mapSize.set(1024, 1024);
      this.keyLight.shadow.camera.near = 0.5;
      this.keyLight.shadow.camera.far = 36;
      const d = 10;
      this.keyLight.shadow.camera.left = -d;
      this.keyLight.shadow.camera.right = d;
      this.keyLight.shadow.camera.top = d;
      this.keyLight.shadow.camera.bottom = -d;
      this.keyLight.shadow.bias = -0.0005;
      this.keyLight.shadow.normalBias = 0.025;
    }
    this.scene.add(this.keyLight);

    this.rimLight = new THREE.DirectionalLight(0x88b4f8, 0.45);
    this.rimLight.position.set(-6, 5, -7);
    this.scene.add(this.rimLight);

    this.grid = new THREE.GridHelper(20, 20, 0x478cbf, 0x2f3744);
    this.grid.position.y = 0.002;
    this.scene.add(this.grid);

    // Gizmo target proxy object so meshes, lights, cameras, and Node3Ds all share one transform gizmo.
    this.gizmoProxy = new THREE.Object3D();
    this.gizmoProxy.visible = false;
    this.scene.add(this.gizmoProxy);

    this.perspCam = new THREE.PerspectiveCamera(55, 16 / 9, 0.05, 500);
    this.orthoCam = new THREE.OrthographicCamera(-8, 8, 4.5, -4.5, 0.05, 500);
    this.activeCam = this.perspCam;

    this.transformControls = new TransformControls(this.perspCam, this.canvas);
    this.transformControls.setSize(1.05);
    this.gizmoHelper = this.transformControls.getHelper();
    this.gizmoHelper.visible = false;
    this.scene.add(this.gizmoHelper);

    // Hardware-accelerated EffectComposer + UnrealBloomPass (disabled automatically on headless SwiftShader)
    this.composer = null;
    this.renderPass = null;
    this.bloomPass = null;
    if (!this.isSoftwareGl) {
      this.composer = new EffectComposer(this.renderer);
      this.renderPass = new RenderPass(this.scene, this.perspCam);
      this.bloomPass = new UnrealBloomPass(new THREE.Vector2(Math.max(1, canvas.clientWidth || 800), Math.max(1, canvas.clientHeight || 450)), 0.28, 0.42, 0.86);
      this.outputPass = new OutputPass();
      this.composer.addPass(this.renderPass);
      this.composer.addPass(this.bloomPass);
      this.composer.addPass(this.outputPass);
    }

    this.geoCache = new Map();
    this.gltfLoader = new GLTFLoader();
    this.gltfCache = new Map();
    this.gltfLoading = new Set();
    this.nodeMeshes = new Map(); // nodeId -> { obj, mat, key, isProxy }
    this.selectedMeta = null;    // { id, parentInvMat }
    this.isDragging = false;
    this.dragStartTransform = null;
    this.lastLiveTransform = null;

    this._mat = new THREE.Matrix4();
    this._localMat = new THREE.Matrix4();
    this._pos = new THREE.Vector3();
    this._quat = new THREE.Quaternion();
    this._scale = new THREE.Vector3();
    this._euler = new THREE.Euler(0, 0, 0, 'YXZ');
    this._pointerNdc = new THREE.Vector2();

    // Wire gizmo drag lifecycle -> FM Engine transforms
    this.transformControls.addEventListener('dragging-changed', (ev) => {
      this.isDragging = !!ev.value;
      if (this.isDragging) {
        this.dragStartTransform = this._extractLocalTransform();
        this.lastLiveTransform = this.dragStartTransform;
      } else if (this.selectedMeta && this.lastLiveTransform) {
        if (this.callbacks.onTransformCommit) {
          this.callbacks.onTransformCommit(this.selectedMeta.id, this.lastLiveTransform, this.dragStartTransform);
        }
        this.dragStartTransform = null;
        this.lastLiveTransform = null;
      }
    });

    this.transformControls.addEventListener('objectChange', () => {
      if (!this.isDragging || !this.selectedMeta) return;
      const tr = this._extractLocalTransform();
      this.lastLiveTransform = tr;
      // Reflect immediately on the rendered mesh so there is zero frame lag
      const entry = this.nodeMeshes.get(this.selectedMeta.id);
      if (entry) {
        entry.obj.position.copy(this.gizmoProxy.position);
        entry.obj.quaternion.copy(this.gizmoProxy.quaternion);
        entry.obj.scale.copy(this.gizmoProxy.scale);
      }
      if (this.callbacks.onTransformLive) {
        this.callbacks.onTransformLive(this.selectedMeta.id, tr);
      }
    });

    this.stats = { draws: 0, triangles: 0, lines: 0, glDraws: 0, words: 0 };
  }

  _extractLocalTransform() {
    this.gizmoProxy.updateMatrix();
    if (this.selectedMeta && this.selectedMeta.parentInvMat) {
      this._localMat.multiplyMatrices(this.selectedMeta.parentInvMat, this.gizmoProxy.matrix);
    } else {
      this._localMat.copy(this.gizmoProxy.matrix);
    }
    this._localMat.decompose(this._pos, this._quat, this._scale);
    this._euler.setFromQuaternion(this._quat, 'YXZ');
    return {
      position: [round3(this._pos.x), round3(this._pos.y), round3(this._pos.z)],
      rotation: [round3(this._euler.x * RAD2DEG), round3(this._euler.y * RAD2DEG), round3(this._euler.z * RAD2DEG)],
      scale: [
        round3(Math.max(0.01, Math.abs(this._scale.x)) * (this._scale.x < 0 ? -1 : 1)),
        round3(Math.max(0.01, Math.abs(this._scale.y)) * (this._scale.y < 0 ? -1 : 1)),
        round3(Math.max(0.01, Math.abs(this._scale.z)) * (this._scale.z < 0 ? -1 : 1)),
      ],
    };
  }

  isGizmoDragging() {
    return this.isDragging || !!this.transformControls.dragging;
  }

  isGizmoHit(clientX, clientY) {
    if (!this.gizmoHelper.visible || !this.transformControls.object) return false;
    const r = this.canvas.getBoundingClientRect();
    if (r.width <= 0 || r.height <= 0) return false;
    this._pointerNdc.x = ((clientX - r.left) / r.width) * 2 - 1;
    this._pointerNdc.y = -((clientY - r.top) / r.height) * 2 + 1;
    this.transformControls.camera = this.activeCam;
    this.transformControls.pointerHover({ x: this._pointerNdc.x, y: this._pointerNdc.y, button: 0 });
    return this.transformControls.axis !== null;
  }

  _geometry(kind) {
    if (this.geoCache.has(kind)) return this.geoCache.get(kind);
    let g;
    switch (kind) {
      case 'sphere': g = new THREE.SphereGeometry(0.5, 32, 20); break;
      case 'quadsphere': {
        g = new THREE.BoxGeometry(1, 1, 1, 8, 8, 8);
        const pos = g.attributes.position;
        for (let i = 0; i < pos.count; i++) {
          const x = pos.getX(i), y = pos.getY(i), z = pos.getZ(i);
          const len = Math.hypot(x, y, z) || 1;
          pos.setXYZ(i, (x / len) * 0.5, (y / len) * 0.5, (z / len) * 0.5);
        }
        g.computeVertexNormals();
        break;
      }
      case 'cylinder': g = new THREE.CylinderGeometry(0.5, 0.5, 1, 28); break;
      case 'cone': g = new THREE.ConeGeometry(0.5, 1, 32); break;
      case 'pyramid': {
        const raw = new THREE.ConeGeometry(0.707, 1, 4);
        raw.rotateY(Math.PI / 4);
        g = raw.toNonIndexed();
        raw.dispose();
        g.computeVertexNormals();
        break;
      }
      case 'capsule': g = new THREE.CapsuleGeometry(0.32, 0.36, 8, 24); break;
      case 'plane': g = new THREE.PlaneGeometry(1, 1); g.rotateX(-Math.PI / 2); break;
      case 'torus': g = new THREE.TorusGeometry(0.42, 0.16, 18, 36); break;
      case 'quad': g = new THREE.PlaneGeometry(1, 1); break;
      case 'triangle': {
        const s = new THREE.Shape();
        s.moveTo(-0.5, -0.433); s.lineTo(0.5, -0.433); s.lineTo(0, 0.5); s.closePath();
        g = new THREE.ShapeGeometry(s);
        break;
      }
      case 'circle': g = new THREE.CircleGeometry(0.5, 32); break;
      case 'polygon': g = new THREE.CircleGeometry(0.5, 6); g.rotateZ(Math.PI / 6); break;
      case 'star': {
        const s = new THREE.Shape();
        for (let i = 0; i < 10; i++) {
          const a = (i / 10) * Math.PI * 2 + Math.PI / 2;
          const r = i % 2 === 0 ? 0.5 : 0.22;
          if (i === 0) s.moveTo(Math.cos(a) * r, Math.sin(a) * r);
          else s.lineTo(Math.cos(a) * r, Math.sin(a) * r);
        }
        s.closePath();
        g = new THREE.ShapeGeometry(s);
        break;
      }
      case 'diamond': {
        const s = new THREE.Shape();
        s.moveTo(0, 0.5); s.lineTo(-0.42, 0); s.lineTo(0, -0.5); s.lineTo(0.42, 0); s.closePath();
        g = new THREE.ShapeGeometry(s);
        break;
      }
      case 'dummy': g = new THREE.OctahedronGeometry(0.28, 0); break;
      case 'box':
      default: g = new THREE.BoxGeometry(1, 1, 1); break;
    }
    this.geoCache.set(kind, g);
    return g;
  }

  _loadGltfIfNeeded(path) {
    if (this.gltfCache.has(path) || this.gltfLoading.has(path)) return;
    const bytes = this.getFileBytes(path);
    if (!bytes) return;
    this.gltfLoading.add(path);
    const copy = bytes.buffer.slice(bytes.byteOffset, bytes.byteOffset + bytes.byteLength);
    this.gltfLoader.parse(
      copy,
      '',
      (gltf) => {
        gltf.scene.traverse((ch) => {
          if (ch.isMesh) {
            ch.castShadow = !this.isSoftwareGl;
            ch.receiveShadow = !this.isSoftwareGl;
          }
        });
        this.gltfCache.set(path, gltf.scene);
        this.gltfLoading.delete(path);
      },
      () => { this.gltfLoading.delete(path); }
    );
  }

  fit() {
    const cw = Math.max(1, this.canvas.clientWidth || 1);
    const ch = Math.max(1, this.canvas.clientHeight || 1);
    const dpr = Math.min(window.devicePixelRatio || 1, this.isSoftwareGl ? 1 : 2);
    const w = Math.max(1, Math.round(cw * dpr));
    const h = Math.max(1, Math.round(ch * dpr));
    if (this.canvas.width !== w || this.canvas.height !== h) {
      this.renderer.setSize(cw, ch, false);
      if (this.composer) {
        this.composer.setPixelRatio(dpr);
        this.composer.setSize(cw, ch);
      }
      if (this.bloomPass) {
        this.bloomPass.setSize(cw, ch);
      }
    }
    return { w, h, dpr };
  }

  _disposeTexSet(set) {
    if (!set) return;
    [set.map, set.normalMap, set.roughnessMap, set.metalnessMap, set.aoMap].forEach((t) => {
      if (t) t.dispose();
    });
  }

  _getMaterialTexSet(matDef) {
    const helpers = window.FMEnvMatHelpers;
    if (!matDef || !helpers) return null;
    const prev = this.matTexCache.get(matDef.id) || null;
    const plan = helpers.viewportMaterialMaps(matDef, prev, performance.now());
    if (!plan) return prev && prev.map ? prev : null;
    if (prev) this._disposeTexSet(prev);
    const maps = plan.maps;
    if (!maps) { this.matTexCache.set(matDef.id, plan); return null; }
    // C++ bakes contain the material tiling (and its anti-repetition variation): map them once.
    const rep = plan.engine ? 1 : Math.max(0.1, Number(matDef.uvScale || 1));
    const mkTex = (buf, srgb) => {
      const t = new THREE.DataTexture(buf, maps.size, maps.size, THREE.RGBAFormat, THREE.UnsignedByteType);
      t.wrapS = THREE.RepeatWrapping;
      t.wrapT = THREE.RepeatWrapping;
      t.repeat.set(rep, rep);
      t.colorSpace = srgb ? THREE.SRGBColorSpace : THREE.NoColorSpace;
      t.magFilter = THREE.LinearFilter;
      t.minFilter = THREE.LinearMipmapLinearFilter;
      t.anisotropy = this.renderer && this.renderer.capabilities ? Math.min(8, this.renderer.capabilities.getMaxAnisotropy()) : 1;
      t.generateMipmaps = true;
      t.needsUpdate = true;
      return t;
    };
    const aoMap = mkTex(maps.ao, false);
    aoMap.channel = 0;
    const set = Object.assign(plan, {
      key: matDef.id + '@' + plan.version + (plan.full ? '' : ':draft'),
      map: mkTex(maps.albedo, true),
      normalMap: mkTex(maps.normal, false),
      roughnessMap: mkTex(maps.roughness, false),
      metalnessMap: mkTex(maps.metallic, false),
      aoMap,
    });
    delete set.maps;
    this.matTexCache.set(matDef.id, set);
    return set;
  }

  _applyEnvironment(rs) {
    const env = rs.env;
    const cc = rs.clearColor || [0.11, 0.13, 0.17];
    const tmMap = {
      linear: THREE.NoToneMapping,
      aces: THREE.ACESFilmicToneMapping,
      neutral: THREE.NeutralToneMapping || THREE.ACESFilmicToneMapping,
      agx: THREE.AgXToneMapping || THREE.ACESFilmicToneMapping,
      reinhard: THREE.ReinhardToneMapping,
    };
    this.renderer.toneMapping = env && env.tonemap ? (tmMap[env.tonemap] ?? THREE.ACESFilmicToneMapping) : THREE.ACESFilmicToneMapping;
    this.renderer.toneMappingExposure = Math.max(0.2, Math.min(3.0, Number(env && env.enabled ? (env.exposure ?? 1.08) : 1.08)));

    const gi = (env && env.gi) || { skyFill: [0.30, 0.33, 0.40], groundFill: [0.16, 0.15, 0.14], totalIndirectEnergy: 0.35 };
    this.hemi.color.setRGB(gi.skyFill[0] * 1.4, gi.skyFill[1] * 1.4, gi.skyFill[2] * 1.4);
    this.hemi.groundColor.setRGB(gi.groundFill[0], gi.groundFill[1], gi.groundFill[2]);
    this.hemi.intensity = Math.max(0.28, 0.55 + (gi.totalIndirectEnergy || 0) * 0.55);
    this.rimLight.intensity = Math.max(0.2, 0.35 + (gi.totalIndirectEnergy || 0) * 0.45);
    if ('environmentIntensity' in this.scene) {
      this.scene.environmentIntensity = Math.max(0.25, 0.75 + (gi.totalIndirectEnergy || 0) * 0.4);
    }

    const useSky = !!(env && env.enabled && env.skyEnabled && env.skyPreset !== 'studio');
    this.sky.visible = useSky;
    if (useSky) {
      this.scene.background = null;
      const u = this.sky.material.uniforms;
      const helpers = window.FMEnvMatHelpers;
      const sd = helpers ? helpers.sunDirectionFromAngles(env.sunElevation, env.sunAzimuth) : [0.45, 0.7, 0.5];
      this._sunVec.set(sd[0], sd[1], sd[2]);
      const z = env.zenithColor || [0.18, 0.42, 0.78];
      const h = env.horizonColor || [0.68, 0.84, 0.96];
      const g = env.groundColor || [0.22, 0.24, 0.28];
      const sc = env.sunColor || [1.0, 0.95, 0.84];
      u.uZenithColor.value.setRGB(z[0], z[1], z[2]);
      u.uHorizonColor.value.setRGB(h[0], h[1], h[2]);
      u.uGroundColor.value.setRGB(g[0], g[1], g[2]);
      u.uSunDir.value.copy(this._sunVec);
      u.uSunColor.value.setRGB(sc[0], sc[1], sc[2]);
      u.uSunEnergy.value = env.sunEnergy ?? 1.6;
      u.uRayleigh.value = env.rayleigh ?? 1.6;
      u.uMie.value = env.mie ?? 0.008;
      u.uMieG.value = env.mieG ?? 0.82;
      u.uCloudsEnabled.value = env.cloudsEnabled ? 1.0 : 0.0;
      u.uCloudCoverage.value = env.cloudCoverage ?? 0.42;
      u.uCloudDensity.value = env.cloudDensity ?? 0.65;
      u.uCloudSpeed.value = env.cloudSpeed ?? 1.0;
      u.uTime.value = rs.timeSec || 0;
      u.uIsNight.value = env.skyPreset === 'night' ? 1.0 : 0.0;
    } else {
      this.scene.background = new THREE.Color(cc[0], cc[1], cc[2]);
    }

    const fd = env && env.enabled ? Number(env.fogDensity || 0) : 0;
    if (fd > 0.0001) {
      const fc = env.fogColor || [0.55, 0.65, 0.78];
      this.scene.fog = new THREE.FogExp2(new THREE.Color(fc[0], fc[1], fc[2]), fd);
    } else {
      this.scene.fog = null;
    }
  }

  drawScene(rs) {
    this._applyEnvironment(rs);
    this.grid.visible = !!rs.showGrid && rs.mode !== 'game';
    this.grid.rotation.x = 0;

    // Light sync
    if (rs.light) {
      const d = rs.light.dir;
      this.keyLight.position.set(d[0] * 14, d[1] * 14, d[2] * 14);
      this.keyLight.color.setRGB(rs.light.color[0], rs.light.color[1], rs.light.color[2]);
      this.keyLight.intensity = Math.max(0.2, rs.light.energy * 1.15);
    }

    // Camera sync
    const aspect = Math.max(1, this.canvas.width) / Math.max(1, this.canvas.height);
    const cam = rs.camera.ortho ? this.orthoCam : this.perspCam;
    if (rs.camera.ortho) {
      const hs = Math.max(1, rs.camera.dist * 0.45);
      cam.left = -hs * aspect; cam.right = hs * aspect;
      cam.top = hs; cam.bottom = -hs;
      cam.updateProjectionMatrix();
    } else {
      cam.fov = rs.camera.fov || 55;
      cam.aspect = aspect;
      cam.updateProjectionMatrix();
    }
    const viewInv = new THREE.Matrix4().fromArray(rs.camera.view).invert();
    viewInv.decompose(this._pos, this._quat, this._scale);
    cam.position.copy(this._pos);
    cam.quaternion.copy(this._quat);
    cam.updateMatrixWorld(true);
    this.activeCam = cam;
    this.transformControls.camera = cam;

    // Sky follows camera so it acts like an infinite skydome
    if (this.sky.visible) {
      this.sky.position.copy(cam.position);
      this.sky.updateMatrixWorld(true);
    }

    const matById = new Map();
    if (Array.isArray(rs.materials)) for (const m of rs.materials) matById.set(m.id, m);

    // Sync nodes (meshes + selected/helper non-mesh 3D nodes)
    const seen = new Set();
    let selNode = null;
    for (const n of rs.nodes) {
      if (n.selected) selNode = n;
      const hasMesh = !!(n.mesh || n.gltfPath);
      if (rs.mode === 'game' && !hasMesh) continue;
      const isHelperType = FM_HELPER_3D.has(n.type);
      const isProxyMarker = !hasMesh && (isHelperType || n.selected);
      if (!hasMesh && !isProxyMarker) continue;

      seen.add(n.id);
      let entry = this.nodeMeshes.get(n.id);
      const wantGltf = n.gltfPath && n.gltfPath.length > 0;
      if (wantGltf) this._loadGltfIfNeeded(n.gltfPath);
      const hasGltf = wantGltf && this.gltfCache.has(n.gltfPath);
      const helperShape =
        (n.type === 'CollisionShape3D' || n.type === 'Area3D' || n.type === 'FogVolume' || n.type === 'FluidVolume3D' || n.type === 'ReflectionProbe' || n.type === 'LightmapGI' || n.type === 'NavigationRegion3D' || n.type === 'NavigationObstacle3D' || n.type === 'OccluderInstance3D' || n.type === 'VisibleOnScreenNotifier3D') ? (n.shape || 'box') :
        (n.type === 'SpotLight3D' || n.type === 'GPUParticles3D') ? 'cone' :
        (n.type === 'RayCast3D' || n.type === 'ShapeCast3D' || n.type === 'Skeleton3D' || n.type === 'SpringArm3D' || n.type === 'Hair3D' || n.type === 'IKSolver3D') ? 'cylinder' :
        (n.type === 'GPUParticlesAttractor3D' || n.type === 'PointLight3D' || n.type === 'OmniLight3D' || n.type === 'AudioOcclusion3D') ? 'sphere' :
        'dummy';
      const desiredKey = hasGltf ? ('gltf:' + n.gltfPath) : (hasMesh ? ('prim:' + n.mesh) : ('proxy:' + n.type + ':' + helperShape));

      if (!entry || entry.key !== desiredKey) {
        if (entry) {
          this.scene.remove(entry.obj);
          this._disposeObj(entry.obj, entry.mat);
        }
        let obj, mat = null;
        if (hasGltf) {
          obj = this.gltfCache.get(n.gltfPath).clone(true);
        } else if (hasMesh) {
          const isUnshaded = n.type === 'Sprite2D' || n.type === 'AnimatedSprite2D' || n.type === 'Label3D';
          mat = isUnshaded
            ? new THREE.MeshBasicMaterial({ color: 0xffffff, side: THREE.DoubleSide })
            : new THREE.MeshStandardMaterial({
                color: 0xffffff,
                roughness: n.type === 'StaticBody3D' || n.type === 'Terrain3D' || n.type === 'AnimatableBody3D' ? 0.85 : n.type === 'Water3D' ? 0.12 : 0.38,
                metalness: n.mesh === 'torus' || n.type === 'Water3D' ? 0.45 : 0.08,
                transparent: n.type === 'Water3D' || n.type === 'Cloth3D',
                opacity: n.type === 'Water3D' ? 0.78 : n.type === 'Cloth3D' ? 0.90 : 1.0,
                side: ['plane', 'quad', 'triangle', 'circle', 'polygon', 'star', 'diamond'].includes(n.mesh) ? THREE.DoubleSide : THREE.FrontSide,
              });
          obj = new THREE.Mesh(this._geometry(n.mesh || 'box'), mat);
          obj.castShadow = !this.isSoftwareGl && n.type !== 'StaticBody3D' && n.type !== 'Terrain3D' && n.type !== 'Water3D' && !isUnshaded;
          obj.receiveShadow = !this.isSoftwareGl && !isUnshaded;
        } else if (n.type === 'Camera3D' || n.type === 'XRCamera3D') {
          obj = this._buildCameraGizmo(n.selected);
        } else if (n.type === 'DirectionalLight3D') {
          obj = this._buildDirectionalLightGizmo(n.color, n.selected);
        } else if (n.type === 'PointLight3D' || n.type === 'OmniLight3D') {
          obj = this._buildPointLightGizmo(n.color, n.selected);
        } else if (n.type === 'SpotLight3D') {
          obj = this._buildSpotLightGizmo(n.color, n.selected);
        } else {
          // Godot-style wireframe markers for other non-mesh 3D nodes
          const col =
            (n.type === 'CollisionShape3D' || n.type === 'Ragdoll3D') ? 0x5fe08a :
            (n.type === 'Area3D' || n.type === 'FluidVolume3D') ? 0x47d8f2 :
            (n.type === 'Joint3D' || n.type === 'HingeJoint3D' || n.type === 'SliderJoint3D' || n.type === 'SpringJoint3D' || n.type === 'ConeTwistJoint3D' || n.type === 'SixDOFJoint3D' || n.type === 'FixedJoint3D' || n.type === 'PinJoint3D' || n.type === 'RayCast3D' || n.type === 'ShapeCast3D') ? 0xff9e66 :
            (n.type === 'AudioStreamPlayer3D' || n.type === 'AudioListener3D' || n.type === 'AudioOcclusion3D' || n.type === 'AudioReverbZone3D') ? 0x6fd0ff :
            (n.type === 'GPUParticles3D' || n.type === 'GPUParticlesAttractor3D' || n.type === 'Hair3D') ? 0xffb8e0 :
            (n.type === 'NavigationRegion3D' || n.type === 'NavigationAgent3D' || n.type === 'NavigationObstacle3D' || n.type === 'NavigationLink3D' || n.type === 'Path3D' || n.type === 'PathFollow3D') ? 0x8ef5c4 :
            (n.type === 'ReflectionProbe' || n.type === 'LightmapGI' || n.type === 'LightmapProbe' || n.type === 'VoxelGI' || n.type === 'SDFGINode' || n.type === 'FogVolume') ? 0xffe08a :
            (n.type === 'SpringArm3D' || n.type === 'CameraShake3D') ? 0xd7b6f5 :
            (n.type === 'Skeleton3D' || n.type === 'BoneAttachment3D' || n.type === 'IKSolver3D' || n.type === 'IKTarget3D') ? 0xf7b267 : 0x6fb0e8;
          mat = new THREE.MeshBasicMaterial({ color: col, wireframe: true, transparent: true, opacity: n.selected ? 0.95 : 0.55 });
          obj = new THREE.Mesh(this._geometry(helperShape), mat);
        }
        this.scene.add(obj);
        entry = { obj, mat, key: desiredKey, isProxy: !hasMesh };
        this.nodeMeshes.set(n.id, entry);
      }

      if (!(this.isDragging && this.selectedMeta && this.selectedMeta.id === n.id)) {
        this._mat.fromArray(n.matrix);
        this._mat.decompose(entry.obj.position, entry.obj.quaternion, entry.obj.scale);
      }
      if (entry.mat && !entry.isProxy) {
        const matDef = n.materialId ? matById.get(n.materialId) : null;
        const texSet = matDef && !entry.mat.isMeshBasicMaterial ? this._getMaterialTexSet(matDef) : null;
        if (texSet) {
          if (entry.matKey !== texSet.key) {
            entry.mat.map = texSet.map;
            entry.mat.normalMap = texSet.normalMap;
            entry.mat.roughnessMap = texSet.roughnessMap;
            entry.mat.metalnessMap = texSet.metalnessMap;
            entry.mat.aoMap = texSet.aoMap;
            entry.mat.roughness = 1.0;
            entry.mat.metalness = 1.0;
            entry.mat.needsUpdate = true;
            entry.matKey = texSet.key;
          }
          const ns = Number(matDef.normalStrength ?? 1.0);
          entry.mat.normalScale.set(ns, ns);
          entry.mat.aoMapIntensity = Number(matDef.aoStrength ?? 1.0);
          entry.mat.color.setRGB(
            Math.min(1, n.color[0] * 0.25 + 0.78),
            Math.min(1, n.color[1] * 0.25 + 0.78),
            Math.min(1, n.color[2] * 0.25 + 0.78)
          );
          const em = matDef.emissive || [0, 0, 0];
          const ee = Number(matDef.emissiveEnergy || 0);
          if (n.selected && rs.mode !== 'game') {
            entry.mat.emissive.setRGB(Math.max(0.22, em[0] * ee), Math.max(0.12, em[1] * ee), Math.max(0.03, em[2] * ee));
          } else {
            entry.mat.emissive.setRGB(em[0] * ee, em[1] * ee, em[2] * ee);
          }
        } else {
          if (entry.matKey) {
            entry.mat.map = null;
            entry.mat.normalMap = null;
            entry.mat.roughnessMap = null;
            entry.mat.metalnessMap = null;
            entry.mat.aoMap = null;
            entry.mat.roughness = n.type === 'StaticBody3D' || n.type === 'Terrain3D' || n.type === 'AnimatableBody3D' ? 0.85 : n.type === 'Water3D' ? 0.12 : 0.38;
            entry.mat.metalness = n.mesh === 'torus' || n.type === 'Water3D' ? 0.45 : 0.08;
            entry.mat.needsUpdate = true;
            entry.matKey = null;
          }
          entry.mat.color.setRGB(n.color[0], n.color[1], n.color[2]);
          if (entry.mat.emissive) {
            if (n.selected && rs.mode !== 'game') entry.mat.emissive.setRGB(0.22, 0.12, 0.03);
            else entry.mat.emissive.setRGB(0, 0, 0);
          }
        }
      } else if (entry.obj && entry.obj.userData && entry.obj.userData.isGizmoGroup) {
        const isLight = !!entry.obj.userData.isLight;
        entry.obj.traverse((ch) => {
          if (!ch.material) return;
          if (isLight && ch.userData.tintLight && n.color) {
            ch.material.color.setRGB(n.color[0], n.color[1], n.color[2]);
          }
          if (ch.userData.accentOnSel) {
            if (n.selected) ch.material.color.setHex(0xffb84d);
            else ch.material.color.setHex(ch.userData.baseHex);
          }
          if (ch.material.transparent) {
            ch.material.opacity = n.selected ? 0.98 : (ch.userData.baseOpacity ?? 0.8);
          }
        });
      } else if (entry.mat && entry.isProxy) {
        entry.mat.opacity = n.selected ? 0.95 : 0.4;
      }
    }

    for (const [id, entry] of this.nodeMeshes.entries()) {
      if (!seen.has(id)) {
        this.scene.remove(entry.obj);
        this._disposeObj(entry.obj, entry.mat);
        this.nodeMeshes.delete(id);
      }
    }

    // Sync TransformControls gizmo
    const gizmoMode = TOOL_TO_MODE[rs.tool || 'move'] || null;
    if (selNode && gizmoMode && rs.mode !== 'game') {
      const parentInvMat = selNode.parentMatrix
        ? new THREE.Matrix4().fromArray(selNode.parentMatrix).invert()
        : null;
      this.selectedMeta = { id: selNode.id, parentInvMat };

      if (!this.isDragging) {
        this._mat.fromArray(selNode.matrix);
        this._mat.decompose(this.gizmoProxy.position, this.gizmoProxy.quaternion, this.gizmoProxy.scale);
        this.gizmoProxy.updateMatrixWorld(true);
      }
      if (this.transformControls.object !== this.gizmoProxy) {
        this.transformControls.attach(this.gizmoProxy);
      }
      const nextSpace = rs.localSpace ? 'local' : 'world';
      const nextTSnap = rs.snap ? (rs.snapTranslate || 0.5) : null;
      const nextRSnap = rs.snap ? THREE.MathUtils.degToRad(rs.snapRotate || 15) : null;
      const nextSSnap = rs.snap ? (rs.snapScale || 0.25) : null;
      if (!this.isDragging) {
        if (this.transformControls.mode !== gizmoMode) this.transformControls.setMode(gizmoMode);
        if (this.transformControls.space !== nextSpace) this.transformControls.setSpace(nextSpace);
        if (this.transformControls.translationSnap !== nextTSnap) this.transformControls.setTranslationSnap(nextTSnap);
        if (this.transformControls.rotationSnap !== nextRSnap) this.transformControls.setRotationSnap(nextRSnap);
        if (this.transformControls.scaleSnap !== nextSSnap) this.transformControls.setScaleSnap(nextSSnap);
      }
      this.gizmoHelper.visible = true;
    } else {
      this.selectedMeta = null;
      if (!this.isDragging) {
        if (this.transformControls.object) this.transformControls.detach();
        this.gizmoHelper.visible = false;
      }
    }

    const bloomStrength = rs.env && rs.env.enabled ? Number(rs.env.bloomIntensity || 0) : 0;
    const useComposer = !!(this.composer && bloomStrength > 0.01 && !this.isSoftwareGl);
    if (useComposer) {
      this.renderPass.camera = cam;
      this.bloomPass.strength = Math.max(0, Math.min(3, bloomStrength));
      this.bloomPass.threshold = Math.max(0.1, Math.min(2.0, Number(rs.env.bloomThreshold ?? 0.85)));
      this.composer.render();
    } else {
      this.renderer.render(this.scene, cam);
    }
    const info = this.renderer.info.render;
    const envLabel = rs.env && rs.env.enabled ? (rs.env.skyPreset + ' + ' + rs.env.giMode) : 'Studio';
    this.stats = {
      draws: rs.nodes.length,
      triangles: info.triangles,
      lines: info.lines,
      glDraws: info.calls,
      words: 0,
      backend: 'Three.js r' + THREE.REVISION + ' (' + envLabel + (useComposer ? ' + Bloom' : '') + ')',
    };
  }

  _disposeObj(obj, mat) {
    if (obj && obj.userData && obj.userData.isGizmoGroup) {
      obj.traverse((ch) => {
        if (ch.geometry && !ch.userData.sharedGeo) ch.geometry.dispose();
        if (ch.material) {
          if (Array.isArray(ch.material)) ch.material.forEach((m) => m.dispose());
          else ch.material.dispose();
        }
      });
    } else if (mat) {
      mat.dispose();
    }
  }

  _buildCameraGizmo(selected) {
    const g = new THREE.Group();
    g.userData = { isGizmoGroup: true, isLight: false };
    const bodyHex = 0x9b72cf;
    const edgeHex = 0xe8d0ff;

    // Cinema camera body (unshaded-bright standard material so it always reads clearly)
    const bodyGeo = new THREE.BoxGeometry(0.64, 0.44, 0.62);
    const bodyMat = new THREE.MeshStandardMaterial({
      color: selected ? 0xffb84d : bodyHex,
      emissive: selected ? 0x553000 : 0x2a1a42,
      roughness: 0.35, metalness: 0.25, transparent: true, opacity: selected ? 0.98 : 0.92,
    });
    const body = new THREE.Mesh(bodyGeo, bodyMat);
    body.userData = { accentOnSel: true, baseHex: bodyHex, baseOpacity: 0.92 };
    g.add(body);

    // Matte box lens hood pointing forward (-Z)
    const lensGeo = new THREE.CylinderGeometry(0.24, 0.16, 0.36, 16);
    lensGeo.rotateX(Math.PI / 2);
    const lensMat = new THREE.MeshStandardMaterial({ color: 0x242030, emissive: 0x161224, roughness: 0.25, metalness: 0.55 });
    const lens = new THREE.Mesh(lensGeo, lensMat);
    lens.position.set(0, 0, -0.46);
    g.add(lens);

    // Glowing glass lens front disc so direction is unmistakable
    const glassGeo = new THREE.CircleGeometry(0.18, 18);
    glassGeo.rotateY(Math.PI);
    const glassMat = new THREE.MeshBasicMaterial({ color: 0x7fd8ff, side: THREE.DoubleSide });
    const glass = new THREE.Mesh(glassGeo, glassMat);
    glass.position.set(0, 0, -0.645);
    g.add(glass);

    // Top dual film reels for classic unmistakable camera silhouette
    const topGeo = new THREE.CylinderGeometry(0.15, 0.15, 0.16, 16);
    topGeo.rotateZ(Math.PI / 2);
    const reel1 = new THREE.Mesh(topGeo, bodyMat.clone());
    reel1.position.set(0, 0.34, -0.14);
    reel1.userData = { accentOnSel: true, baseHex: bodyHex, baseOpacity: 0.92, sharedGeo: true };
    const reel2 = new THREE.Mesh(topGeo, bodyMat.clone());
    reel2.position.set(0, 0.34, 0.18);
    reel2.userData = { accentOnSel: true, baseHex: bodyHex, baseOpacity: 0.92, sharedGeo: false };
    g.add(reel1, reel2);

    // Translucent frustum pyramid cone + crisp edges pointing forward (-Z)
    const d = 1.65, hw = 0.78, hh = 0.48;
    const pts = new Float32Array([
      0, 0, -0.32, -hw,  hh, -d,
      0, 0, -0.32,  hw,  hh, -d,
      0, 0, -0.32,  hw, -hh, -d,
      0, 0, -0.32, -hw, -hh, -d,
      -hw,  hh, -d,  hw,  hh, -d,
       hw,  hh, -d,  hw, -hh, -d,
       hw, -hh, -d, -hw, -hh, -d,
      -hw, -hh, -d, -hw,  hh, -d,
      // Top UP triangle indicator
      -0.24, hh + 0.08, -d, 0.24, hh + 0.08, -d,
      -0.24, hh + 0.08, -d, 0, hh + 0.36, -d,
       0.24, hh + 0.08, -d, 0, hh + 0.36, -d,
    ]);
    const fGeo = new THREE.BufferGeometry();
    fGeo.setAttribute('position', new THREE.BufferAttribute(pts, 3));
    const fMat = new THREE.LineBasicMaterial({ color: selected ? 0xffb84d : edgeHex, transparent: true, opacity: selected ? 1.0 : 0.88 });
    const lines = new THREE.LineSegments(fGeo, fMat);
    lines.userData = { accentOnSel: true, baseHex: edgeHex, baseOpacity: 0.88 };
    g.add(lines);
    return g;
  }

  _buildDirectionalLightGizmo(colorArr, selected) {
    const g = new THREE.Group();
    g.userData = { isGizmoGroup: true, isLight: true };
    const col = new THREE.Color().setRGB(colorArr ? colorArr[0] : 1, colorArr ? colorArr[1] : 0.92, colorArr ? colorArr[2] : 0.55);

    // Sun disc + glowing core + chunky 3D ray spikes + parallel arrow shafts along +Z
    const coreGeo = new THREE.SphereGeometry(0.22, 18, 14);
    const coreMat = new THREE.MeshBasicMaterial({ color: col.clone(), transparent: true, opacity: 0.98 });
    const core = new THREE.Mesh(coreGeo, coreMat);
    core.userData = { tintLight: true, baseOpacity: 0.98 };
    g.add(core);

    const ringGeo = new THREE.TorusGeometry(0.42, 0.032, 8, 28);
    const ringMat = new THREE.MeshBasicMaterial({ color: col.clone(), transparent: true, opacity: selected ? 1.0 : 0.9 });
    const ring = new THREE.Mesh(ringGeo, ringMat);
    ring.userData = { tintLight: true, baseOpacity: 0.9 };
    g.add(ring);

    // 8 chunky radial sun rays so it looks unmistakably like a Sun/Light even at mobile DPI
    const spikeGeo = new THREE.ConeGeometry(0.055, 0.24, 6);
    spikeGeo.rotateZ(-Math.PI / 2);
    for (let i = 0; i < 8; i++) {
      const a = (i / 8) * Math.PI * 2;
      const sp = new THREE.Mesh(spikeGeo, ringMat.clone());
      sp.position.set(Math.cos(a) * 0.58, Math.sin(a) * 0.58, 0);
      sp.rotation.z = a;
      sp.userData = { tintLight: true, baseOpacity: 0.9, sharedGeo: i > 0 };
      g.add(sp);
    }

    // Main center direction arrow pointing forward (+Z light dir)
    const shaftGeo = new THREE.CylinderGeometry(0.025, 0.025, 1.35, 8);
    shaftGeo.rotateX(Math.PI / 2);
    const shaft = new THREE.Mesh(shaftGeo, ringMat.clone());
    shaft.position.set(0, 0, 0.85);
    shaft.userData = { tintLight: true, baseOpacity: 0.9 };
    g.add(shaft);

    const headGeo = new THREE.ConeGeometry(0.11, 0.28, 10);
    headGeo.rotateX(Math.PI / 2);
    const head = new THREE.Mesh(headGeo, coreMat.clone());
    head.position.set(0, 0, 1.62);
    head.userData = { tintLight: true, baseOpacity: 0.98 };
    g.add(head);

    // 4 parallel outer rays for directional light clarity
    const rPts = [];
    for (const [ox, oy] of [[0.30, 0], [-0.30, 0], [0, 0.30], [0, -0.30]]) {
      rPts.push(ox, oy, 0.15, ox, oy, 1.25);
      rPts.push(ox, oy, 1.25, ox + 0.06, oy, 1.08);
      rPts.push(ox, oy, 1.25, ox - 0.06, oy, 1.08);
    }
    const rGeo = new THREE.BufferGeometry();
    rGeo.setAttribute('position', new THREE.BufferAttribute(new Float32Array(rPts), 3));
    const rMat = new THREE.LineBasicMaterial({ color: col.clone(), transparent: true, opacity: selected ? 1.0 : 0.88 });
    const rays = new THREE.LineSegments(rGeo, rMat);
    rays.userData = { tintLight: true, baseOpacity: 0.88 };
    g.add(rays);
    return g;
  }

  _buildPointLightGizmo(colorArr, selected) {
    const g = new THREE.Group();
    g.userData = { isGizmoGroup: true, isLight: true };
    const col = new THREE.Color().setRGB(colorArr ? colorArr[0] : 1, colorArr ? colorArr[1] : 0.88, colorArr ? colorArr[2] : 0.55);

    const bulbGeo = new THREE.SphereGeometry(0.18, 16, 12);
    const bulbMat = new THREE.MeshBasicMaterial({ color: col.clone(), transparent: true, opacity: 0.95 });
    const bulb = new THREE.Mesh(bulbGeo, bulbMat);
    bulb.userData = { tintLight: true, baseOpacity: 0.95 };
    g.add(bulb);

    const pts = [];
    const segs = 28, R = 0.52;
    for (let i = 0; i < segs; i++) {
      const a0 = (i / segs) * Math.PI * 2, a1 = ((i + 1) / segs) * Math.PI * 2;
      pts.push(Math.cos(a0) * R, Math.sin(a0) * R, 0, Math.cos(a1) * R, Math.sin(a1) * R, 0);
      pts.push(Math.cos(a0) * R, 0, Math.sin(a0) * R, Math.cos(a1) * R, 0, Math.sin(a1) * R);
      pts.push(0, Math.cos(a0) * R, Math.sin(a0) * R, 0, Math.cos(a1) * R, Math.sin(a1) * R);
    }
    const rGeo = new THREE.BufferGeometry();
    rGeo.setAttribute('position', new THREE.BufferAttribute(new Float32Array(pts), 3));
    const rMat = new THREE.LineBasicMaterial({ color: col.clone(), transparent: true, opacity: selected ? 0.98 : 0.72 });
    const rings = new THREE.LineSegments(rGeo, rMat);
    rings.userData = { tintLight: true, baseOpacity: 0.72 };
    g.add(rings);
    return g;
  }

  _buildSpotLightGizmo(colorArr, selected) {
    const g = new THREE.Group();
    g.userData = { isGizmoGroup: true, isLight: true };
    const col = new THREE.Color().setRGB(colorArr ? colorArr[0] : 1, colorArr ? colorArr[1] : 0.92, colorArr ? colorArr[2] : 0.65);

    const lampGeo = new THREE.CylinderGeometry(0.14, 0.24, 0.34, 16);
    lampGeo.rotateX(Math.PI / 2);
    const lampMat = new THREE.MeshBasicMaterial({ color: col.clone(), transparent: true, opacity: 0.92 });
    const lamp = new THREE.Mesh(lampGeo, lampMat);
    lamp.userData = { tintLight: true, baseOpacity: 0.92 };
    g.add(lamp);

    const pts = [];
    const segs = 20, d = 1.65, R = 0.76;
    for (let i = 0; i < segs; i++) {
      const a0 = (i / segs) * Math.PI * 2, a1 = ((i + 1) / segs) * Math.PI * 2;
      pts.push(Math.cos(a0) * R, Math.sin(a0) * R, -d, Math.cos(a1) * R, Math.sin(a1) * R, -d);
      if (i % 5 === 0) pts.push(0, 0, -0.15, Math.cos(a0) * R, Math.sin(a0) * R, -d);
    }
    const cGeo = new THREE.BufferGeometry();
    cGeo.setAttribute('position', new THREE.BufferAttribute(new Float32Array(pts), 3));
    const cMat = new THREE.LineBasicMaterial({ color: col.clone(), transparent: true, opacity: selected ? 0.98 : 0.80 });
    const cone = new THREE.LineSegments(cGeo, cMat);
    cone.userData = { tintLight: true, baseOpacity: 0.80 };
    g.add(cone);
    return g;
  }

  dispose() {
    this.transformControls.dispose();
    this.scene.remove(this.gizmoHelper);
    if (this.sky) {
      this.scene.remove(this.sky);
      this.sky.geometry.dispose();
      this.sky.material.dispose();
    }
    if (this.composer) {
      this.composer.dispose();
      this.composer = null;
    }
    for (const entry of this.nodeMeshes.values()) {
      this.scene.remove(entry.obj);
      this._disposeObj(entry.obj, entry.mat);
    }
    this.nodeMeshes.clear();
    for (const v of this.matTexCache.values()) this._disposeTexSet(v);
    this.matTexCache.clear();
    for (const g of this.geoCache.values()) g.dispose();
    this.geoCache.clear();
    this.envRT.dispose();
    this.renderer.dispose();
  }
}
