// ============================================================================
// FM Engine — WebGL2 renderer for the C++ & Web editor (web-preview/js/renderer.js)
// ----------------------------------------------------------------------------
// WebGL2 executor for the RHI command stream + customizable procedural Sky,
// volumetric FBM clouds, multi-bounce GI lighting, fog, tonemapping, and
// synthesized triplanar PBR MaterialCraft/TextureCraft maps.
// ============================================================================
(function (global) {
  'use strict';

  const CAMERA_FLOATS = 64, DRAW_STRIDE = 24, LINE_STRIDE = 7, PARTICLE_STRIDE = 8;
  const OP = { BEGIN: 1, END: 2, CLEAR: 3, VIEWPORT: 4, PIPELINE: 5, VIEW_PROJ: 6, MATERIAL: 7,
    VERTEX_BUF: 8, INDEX_BUF: 9, DRAW: 10, DRAW_INDEXED: 11, UNSUPPORTED: 255 };
  const BUF = { LINES: 1, OVERLAY: 2, DRAWS: 3, PARTICLES: 4, MESH_VB: 0x10000, MESH_IB: 0x20000 };
  const UNSUPPORTED_NAMES = { 1: 'setScissor', 2: 'setRenderTarget(offscreen)', 3: 'setTexture', 4: 'setSampler',
    5: 'setComputeBuffer', 6: 'setComputeTexture', 7: 'dispatch' };

  const SKY_VS = `#version 300 es
const vec2 POS[3] = vec2[3](vec2(-1.0,-1.0), vec2(3.0,-1.0), vec2(-1.0,3.0));
out vec2 vNdc;
void main() {
  vNdc = POS[gl_VertexID];
  gl_Position = vec4(vNdc, 0.9999, 1.0);
}`;

  const SKY_FS = `#version 300 es
precision highp float;
in vec2 vNdc;
uniform mat4 uInvViewProj;
uniform vec3 uEye;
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
uniform float uExposure;
uniform int uTonemapMode;
uniform float uVignette;
uniform float uSkyPresetNight;
out vec4 frag;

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
vec3 applyTonemap(vec3 c, int mode, float exposure) {
  c *= exposure;
  if (mode == 0) return clamp(c, 0.0, 1.0);
  if (mode == 4) return c / (1.0 + c);
  if (mode == 2 || mode == 3) {
    vec3 x = c * 0.85;
    return clamp((x * (2.2 * x + 0.08)) / (x * (2.1 * x + 0.6) + 0.05), 0.0, 1.0);
  }
  return clamp((c * (2.51 * c + 0.03)) / (c * (2.43 * c + 0.59) + 0.14), 0.0, 1.0);
}

void main() {
  vec4 pNear = uInvViewProj * vec4(vNdc, -1.0, 1.0);
  vec4 pFar  = uInvViewProj * vec4(vNdc,  1.0, 1.0);
  vec3 dir = normalize(pFar.xyz / max(abs(pFar.w), 1e-5) - pNear.xyz / max(abs(pNear.w), 1e-5));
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

  if (uSkyPresetNight > 0.5 && dir.y > 0.04) {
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

  vec3 mapped = applyTonemap(max(skyCol, vec3(0.0)), uTonemapMode, uExposure);
  if (uVignette > 0.001) {
    float vig = smoothstep(1.45, 0.35, length(vNdc));
    mapped *= mix(1.0, vig, clamp(uVignette * 0.65, 0.0, 0.85));
  }
  frag = vec4(pow(clamp(mapped, 0.0, 1.0), vec3(1.0 / 2.2)), 1.0);
}`;

  const MESH_VS = `#version 300 es
layout(location=0) in vec3 aPos;
layout(location=1) in vec3 aNormal;
uniform mat4 uViewProj;
uniform mat4 uModel;
uniform mat3 uNormalMat;
out vec3 vNormal;
out vec3 vWorld;
out vec3 vObjPos;
out vec3 vObjNormal;
out float vFoam;
void main() {
  vec4 w = uModel * vec4(aPos, 1.0);
  vFoam = max(length(aNormal) - 1.0, 0.0);  // Water3D: |n| = 1 + foam
  vWorld = w.xyz;
  vObjPos = aPos;
  vObjNormal = normalize(aNormal);
  vNormal = normalize(uNormalMat * aNormal);
  gl_Position = uViewProj * w;
}`;

  const MESH_FS = `#version 300 es
precision highp float;
in vec3 vNormal;
in vec3 vWorld;
in vec3 vObjPos;
in vec3 vObjNormal;
in float vFoam;
uniform vec4 uColor;
uniform vec3 uLightDir;
uniform vec3 uLightColor;
uniform float uEnergy;
uniform vec3 uEye;
uniform float uSelected;
uniform float uUnshaded;
uniform vec3 uSkyFill;
uniform vec3 uGroundFill;
uniform vec3 uSkyZenith;
uniform vec3 uSkyHorizon;
uniform float uGiIndirect;
uniform vec3 uFogColor;
uniform float uFogDensity;
uniform float uExposure;
uniform int uTonemapMode;
uniform float uVignette;
uniform float uHasTex;
uniform float uUvScale;
uniform float uNormalStrength;
uniform float uAoStrength;
uniform vec3 uEmissive;
uniform sampler2D uAlbedoTex;
uniform sampler2D uNormalTex;
uniform sampler2D uRoughTex;
uniform sampler2D uMetalTex;
uniform sampler2D uAoTex;
out vec4 frag;

vec3 triSample(sampler2D tex, vec3 p, vec3 w, float scale) {
  vec3 x = texture(tex, p.zy * scale + 0.5).rgb;
  vec3 y = texture(tex, p.xz * scale + 0.5).rgb;
  vec3 z = texture(tex, p.xy * scale + 0.5).rgb;
  return x * w.x + y * w.y + z * w.z;
}
// Triplanar tangent-space normal mapping (whiteout-style): each projection's
// normal-map xy perturbs the normal in that projection's own plane.
vec3 triNormal(vec3 p, vec3 w, float scale, vec3 nObj, float strength) {
  vec2 tx = (texture(uNormalTex, p.zy * scale + 0.5).xy * 2.0 - 1.0) * strength;
  vec2 ty = (texture(uNormalTex, p.xz * scale + 0.5).xy * 2.0 - 1.0) * strength;
  vec2 tz = (texture(uNormalTex, p.xy * scale + 0.5).xy * 2.0 - 1.0) * strength;
  vec3 nx = vec3(nObj.x, nObj.y + tx.y, nObj.z + tx.x);
  vec3 ny = vec3(nObj.x + ty.x, nObj.y, nObj.z + ty.y);
  vec3 nz = vec3(nObj.x + tz.x, nObj.y + tz.y, nObj.z);
  return normalize(nx * w.x + ny * w.y + nz * w.z);
}
// Orthonormal frame around a normal (same construction in object and world
// space, so an object-space perturbation can be re-expressed in world space).
mat3 frameOf(vec3 nn) {
  vec3 upRef = abs(nn.y) < 0.92 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0);
  vec3 t = normalize(cross(upRef, nn));
  return mat3(t, cross(nn, t), nn);
}
const float PI = 3.14159265;
float dGGX(float ndh, float a) {
  float a2 = a * a;
  float d = ndh * ndh * (a2 - 1.0) + 1.0;
  return a2 / (PI * d * d);
}
float vSmithGGX(float ndv, float ndl, float a) {
  // height-correlated Smith visibility (includes the 1/(4 ndl ndv) term)
  float a2 = a * a;
  float gv = ndl * sqrt(ndv * ndv * (1.0 - a2) + a2);
  float gl = ndv * sqrt(ndl * ndl * (1.0 - a2) + a2);
  return 0.5 / max(gv + gl, 1e-5);
}
vec3 fSchlick(vec3 f0, float vdh) {
  return f0 + (1.0 - f0) * pow(1.0 - vdh, 5.0);
}
// Karis' analytic environment BRDF approximation (split-sum, no LUT).
vec2 envBRDF(float ndv, float rough) {
  vec4 c0 = vec4(-1.0, -0.0275, -0.572, 0.022);
  vec4 c1 = vec4(1.0, 0.0425, 1.04, -0.04);
  vec4 r = rough * c0 + c1;
  float a004 = min(r.x * r.x, exp2(-9.28 * ndv)) * r.x + r.y;
  return vec2(-1.04, 1.04) * a004 + r.zw;
}
vec3 applyTonemap(vec3 c, int mode, float exposure) {
  c *= exposure;
  if (mode == 0) return clamp(c, 0.0, 1.0);
  if (mode == 4) return c / (1.0 + c);
  if (mode == 2 || mode == 3) {
    vec3 x = c * 0.85;
    return clamp((x * (2.2 * x + 0.08)) / (x * (2.1 * x + 0.6) + 0.05), 0.0, 1.0);
  }
  return clamp((c * (2.51 * c + 0.03)) / (c * (2.43 * c + 0.59) + 0.14), 0.0, 1.0);
}

void main() {
  vec3 base = uColor.rgb;
  float rough = 0.42;
  float metal = 0.08;
  float ao = 1.0;
  vec3 n = normalize(vNormal);
  if (!gl_FrontFacing) n = -n;

  if (uHasTex > 0.5) {
    vec3 nObj = normalize(vObjNormal);
    vec3 nw = pow(abs(nObj), vec3(4.0));
    nw /= max(nw.x + nw.y + nw.z, 1e-4);
    float sc = max(0.1, uUvScale);
    // baked albedo is sRGB: shade in linear space
    vec3 texAlb = pow(triSample(uAlbedoTex, vObjPos, nw, sc), vec3(2.2));
    base = mix(texAlb, texAlb * uColor.rgb * 1.15, 0.35);
    rough = clamp(triSample(uRoughTex, vObjPos, nw, sc).r, 0.04, 1.0);
    metal = clamp(triSample(uMetalTex, vObjPos, nw, sc).r, 0.0, 1.0);
    ao = mix(1.0, clamp(triSample(uAoTex, vObjPos, nw, sc).r, 0.05, 1.0), clamp(uAoStrength, 0.0, 1.0));
    // perturb in object space, then re-express the result in the world-space frame
    vec3 nPert = triNormal(vObjPos, nw, sc, nObj, clamp(uNormalStrength, 0.0, 2.0));
    vec3 local = transpose(frameOf(nObj)) * nPert;
    n = normalize(frameOf(n) * local);
  }

  vec3 c;
  if (uUnshaded > 1.5) {
    // Water3D (OceanFFT): fresnel sky reflection, GGX sun glint, subsurface
    // scattering towards the sun on wave crests, Jacobian foam — after
    // GodotOceanWaves water.gdshader (MIT, (c) 2024 Ethan Truong).
    vec3 l = normalize(uLightDir);
    vec3 v = normalize(uEye - vWorld);
    vec3 wn = normalize(vNormal);
    float foam = clamp(vFoam, 0.0, 1.0);
    float rgh = 0.4 * 0.25 + foam * 0.5;
    float ndl = max(dot(wn, l), 0.0);
    float ndv = max(dot(wn, v), 1e-4);
    vec3 hv = normalize(l + v);
    float a = max(rgh * rgh, 0.002);
    float fres = 0.02 + 0.98 * pow(1.0 - ndv, 5.0) / (1.0 + 22.7 * pow(rgh, 1.5));
    vec3 r = reflect(-v, wn);
    // Reflected environment = the procedural sky's own zenith/horizon gradient
    // (no warm GI bounce term); downward reflections see the horizon haze.
    vec3 sky = mix(uSkyHorizon, uSkyZenith, sqrt(clamp(r.y, 0.0, 1.0))) + uLightColor * pow(max(dot(r, l), 0.0), 900.0) * uEnergy * 0.6;
    float sssH = max(0.0, vObjPos.y + 2.5) * pow(max(dot(l, -v), 0.0), 4.0) * pow(0.5 - 0.5 * dot(l, wn), 3.0);
    vec3 sss = vec3(0.9, 1.15, 0.85) * base * (sssH * 2.2 + 0.25 * max(dot(l, -v), 0.0)) * uLightColor * uEnergy;
    vec3 body = base * (0.35 + 0.65 * ndl) * uLightColor * uEnergy * 0.5 + base * uSkyZenith * 0.6 + sss;
    vec3 glint = dGGX(max(dot(wn, hv), 0.0), a) * vSmithGGX(ndv, ndl, a) * fSchlick(vec3(0.02), max(dot(v, hv), 0.0)) * uLightColor * uEnergy * ndl * PI;
    c = mix(body, sky, fres) + glint * (1.0 - foam);
    vec3 foamCol = vec3(0.73, 0.67, 0.62) * ((0.35 + 0.65 * ndl) * uLightColor * uEnergy * 0.6 + uSkyZenith * 0.5);
    c = mix(c, foamCol, foam);
  } else if (uUnshaded > 0.5) {
    c = base;
  } else {
    // Cook-Torrance: GGX distribution, height-correlated Smith visibility,
    // Schlick Fresnel; Lambert diffuse weighted by (1 - F)(1 - metal).
    vec3 l = normalize(uLightDir);
    vec3 v = normalize(uEye - vWorld);
    vec3 h = normalize(l + v);
    float ndl = max(dot(n, l), 0.0);
    float ndv = max(dot(n, v), 1e-4);
    float ndh = max(dot(n, h), 0.0);
    float vdh = max(dot(v, h), 0.0);
    float a = max(rough * rough, 0.002);
    vec3 f0 = mix(vec3(0.04), base, metal);
    vec3 F = fSchlick(f0, vdh);
    vec3 spec = dGGX(ndh, a) * vSmithGGX(ndv, ndl, a) * F;
    vec3 kd = (1.0 - F) * (1.0 - metal);
    vec3 direct = (kd * base / PI + spec) * uLightColor * uEnergy * ndl * PI;
    // hemisphere ambient + split-sum specular ambient
    float skyW = 0.5 + 0.5 * n.y;
    vec3 hemiCol = mix(uGroundFill, uSkyFill, skyW);
    float bounce = (0.35 + 0.65 * max(-n.y * 0.5 + 0.5, 0.0)) * uGiIndirect * 0.45;
    vec3 irradiance = hemiCol * 0.55 + uSkyFill * bounce;
    vec3 r = reflect(-v, n);
    vec3 envSpec = mix(uGroundFill, uSkyFill, clamp(0.5 + 0.5 * r.y, 0.0, 1.0));
    envSpec = mix(envSpec, irradiance, rough);
    vec2 ab = envBRDF(ndv, rough);
    vec3 ambient = (base * (1.0 - metal) * irradiance + envSpec * (f0 * ab.x + ab.y) * 0.6) * ao;
    c = direct + ambient + uEmissive;
  }

  if (uFogDensity > 0.0001) {
    float dist = length(uEye - vWorld);
    float fogAmt = 1.0 - exp(-pow(dist * uFogDensity * 1.15, 2.0));
    c = mix(c, uFogColor, clamp(fogAmt, 0.0, 0.92));
  }

  c = applyTonemap(max(c, vec3(0.0)), uTonemapMode, uExposure);

  if (uSelected > 0.5) {
    float rim = 1.0 - abs(dot(n, normalize(uEye - vWorld)));
    c = mix(c, vec3(1.0, 0.62, 0.2), 0.18 + 0.45 * pow(rim, 2.0));
  }
  frag = vec4(pow(clamp(c, 0.0, 1.0), vec3(1.0 / 2.2)), uColor.a);
}`;

  const LINE_VS = `#version 300 es
layout(location=0) in vec3 aPos;
layout(location=1) in vec4 aColor;
uniform mat4 uViewProj;
out vec4 vColor;
void main() { vColor = aColor; gl_Position = uViewProj * vec4(aPos, 1.0); }`;

  const LINE_FS = `#version 300 es
precision mediump float;
in vec4 vColor;
out vec4 frag;
void main() { frag = vColor; }`;

  function compile(gl, type, src) {
    const s = gl.createShader(type);
    gl.shaderSource(s, src);
    gl.compileShader(s);
    if (!gl.getShaderParameter(s, gl.COMPILE_STATUS)) {
      const log = gl.getShaderInfoLog(s);
      gl.deleteShader(s);
      throw new Error('Shader compile failed: ' + log);
    }
    return s;
  }
  // FluidVolume3D particles (C++ SPHFluid3D): instanced camera-facing quads
  // shaded as spheres (view-space normal reconstructed per fragment, depth
  // corrected so particles intersect each other and the scene correctly).
  const PARTICLE_VS = `#version 300 es
layout(location=0) in vec4 aPosR;   // world xyz, radius
layout(location=1) in vec4 aColor;  // rgb, alpha (<1 = foam / bubble)
uniform mat4 uViewProj;
uniform mat4 uView;
out vec2 vUv;
out vec4 vColor;
out vec3 vCenterV;
out float vRadius;
const vec2 C[4] = vec2[4](vec2(-1.0,-1.0), vec2(1.0,-1.0), vec2(-1.0,1.0), vec2(1.0,1.0));
void main() {
  vec2 c = C[gl_VertexID];
  vec3 right = vec3(uView[0][0], uView[1][0], uView[2][0]);
  vec3 up = vec3(uView[0][1], uView[1][1], uView[2][1]);
  vec3 wp = aPosR.xyz + (right * c.x + up * c.y) * aPosR.w;
  vUv = c;
  vColor = aColor;
  vCenterV = (uView * vec4(aPosR.xyz, 1.0)).xyz;
  vRadius = aPosR.w;
  gl_Position = uViewProj * vec4(wp, 1.0);
}`;
  const PARTICLE_FS = `#version 300 es
precision highp float;
in vec2 vUv;
in vec4 vColor;
in vec3 vCenterV;
in float vRadius;
uniform mat4 uProj;
uniform vec3 uLightDirV;
uniform vec3 uLightColor;
uniform float uEnergy;
out vec4 frag;
void main() {
  float r2 = dot(vUv, vUv);
  if (r2 > 1.0) discard;
  vec3 n = vec3(vUv, sqrt(1.0 - r2));
  vec3 pv = vCenterV + n * vRadius;
  vec4 clip = uProj * vec4(pv, 1.0);
  gl_FragDepth = clamp(clip.z / clip.w * 0.5 + 0.5, 0.0, 1.0);
  vec3 L = normalize(uLightDirV);
  vec3 V = vec3(0.0, 0.0, 1.0);
  float ndl = max(dot(n, L), 0.0);
  vec3 H = normalize(L + V);
  float spec = pow(max(dot(n, H), 0.0), 64.0);
  float fres = pow(1.0 - max(n.z, 0.0), 3.0);
  vec3 base = vColor.rgb;
  vec3 col = base * (0.30 + 0.75 * ndl * uEnergy * uLightColor) + uLightColor * spec * 0.6 * uEnergy + vec3(0.55, 0.75, 1.0) * fres * 0.35;
  if (vColor.a < 0.999) col = mix(col, vec3(1.0), 0.35);
  col = col / (1.0 + col * 0.25);
  frag = vec4(pow(col, vec3(1.0 / 1.1)), 1.0);
}`;

  function program(gl, vs, fs) {
    const p = gl.createProgram();
    gl.attachShader(p, compile(gl, gl.VERTEX_SHADER, vs));
    gl.attachShader(p, compile(gl, gl.FRAGMENT_SHADER, fs));
    gl.linkProgram(p);
    if (!gl.getProgramParameter(p, gl.LINK_STATUS)) throw new Error('Program link failed: ' + gl.getProgramInfoLog(p));
    const u = {};
    for (let i = 0, n = gl.getProgramParameter(p, gl.ACTIVE_UNIFORMS); i < n; ++i) {
      const info = gl.getActiveUniform(p, i);
      u[info.name] = gl.getUniformLocation(p, info.name);
    }
    return { p, u };
  }

  function mul4(a, b, out) {
    for (let c = 0; c < 4; ++c)
      for (let r = 0; r < 4; ++r) {
        let s = 0;
        for (let k = 0; k < 4; ++k) s += a[k * 4 + r] * b[c * 4 + k];
        out[c * 4 + r] = s;
      }
    return out;
  }

  function inv4(m, out) {
    const m00 = m[0], m01 = m[1], m02 = m[2], m03 = m[3];
    const m10 = m[4], m11 = m[5], m12 = m[6], m13 = m[7];
    const m20 = m[8], m21 = m[9], m22 = m[10], m23 = m[11];
    const m30 = m[12], m31 = m[13], m32 = m[14], m33 = m[15];
    const b00 = m00 * m11 - m01 * m10, b01 = m00 * m12 - m02 * m10;
    const b02 = m00 * m13 - m03 * m10, b03 = m01 * m12 - m02 * m11;
    const b04 = m01 * m13 - m03 * m11, b05 = m02 * m13 - m03 * m12;
    const b06 = m20 * m31 - m21 * m30, b07 = m20 * m32 - m22 * m30;
    const b08 = m20 * m33 - m23 * m30, b09 = m21 * m32 - m22 * m31;
    const b10 = m21 * m33 - m23 * m31, b11 = m22 * m33 - m23 * m32;
    let det = b00 * b11 - b01 * b10 + b02 * b09 + b03 * b08 - b04 * b07 + b05 * b06;
    if (Math.abs(det) < 1e-12) det = det < 0 ? -1e-12 : 1e-12;
    det = 1.0 / det;
    out[0] = (m11 * b11 - m12 * b10 + m13 * b09) * det;
    out[1] = (m02 * b10 - m01 * b11 - m03 * b09) * det;
    out[2] = (m31 * b05 - m32 * b04 + m33 * b03) * det;
    out[3] = (m22 * b04 - m21 * b05 - m23 * b03) * det;
    out[4] = (m12 * b08 - m10 * b11 - m13 * b07) * det;
    out[5] = (m00 * b11 - m02 * b08 + m03 * b07) * det;
    out[6] = (m32 * b02 - m30 * b05 - m33 * b01) * det;
    out[7] = (m20 * b05 - m22 * b02 + m23 * b01) * det;
    out[8] = (m10 * b10 - m11 * b08 + m13 * b06) * det;
    out[9] = (m01 * b08 - m00 * b10 - m03 * b06) * det;
    out[10] = (m30 * b04 - m31 * b02 + m33 * b00) * det;
    out[11] = (m21 * b02 - m20 * b04 - m23 * b00) * det;
    out[12] = (m11 * b07 - m10 * b09 - m12 * b06) * det;
    out[13] = (m00 * b09 - m01 * b07 + m02 * b06) * det;
    out[14] = (m31 * b01 - m30 * b03 - m32 * b00) * det;
    out[15] = (m20 * b03 - m21 * b01 + m22 * b00) * det;
    return out;
  }

  function normalMat(m, out) {
    const a = m[0], b = m[1], c = m[2], d = m[4], e = m[5], f = m[6], g = m[8], h = m[9], i = m[10];
    const c00 = e * i - h * f, c01 = -(b * i - h * c), c02 = b * f - e * c;
    const c10 = -(d * i - g * f), c11 = a * i - g * c, c12 = -(a * f - d * c);
    const c20 = d * h - g * e, c21 = -(a * h - g * b), c22 = a * e - d * b;
    let det = a * c00 + d * c01 + g * c02;
    if (Math.abs(det) < 1e-12) det = det < 0 ? -1e-12 : 1e-12;
    const k = 1 / det;
    out[0] = c00 * k; out[1] = c10 * k; out[2] = c20 * k;
    out[3] = c01 * k; out[4] = c11 * k; out[5] = c21 * k;
    out[6] = c02 * k; out[7] = c12 * k; out[8] = c22 * k;
    return out;
  }

  const TONEMAP_ID = { linear: 0, aces: 1, neutral: 2, agx: 3, reinhard: 4 };

  class Renderer {
    constructor(canvas) {
      const gl = canvas.getContext('webgl2', { antialias: true, alpha: false, preserveDrawingBuffer: false });
      if (!gl) throw new Error('WebGL2 is not available in this browser; the FM editor viewport requires it.');
      this.canvas = canvas;
      this.gl = gl;
      this.sky = program(gl, SKY_VS, SKY_FS);
      this.skyVao = gl.createVertexArray();
      this.mesh = program(gl, MESH_VS, MESH_FS);
      this.line = program(gl, LINE_VS, LINE_FS);
      this.particle = program(gl, PARTICLE_VS, PARTICLE_FS);
      this.particleVao = gl.createVertexArray();
      this.particleVbo = gl.createBuffer();
      gl.bindVertexArray(this.particleVao);
      gl.bindBuffer(gl.ARRAY_BUFFER, this.particleVbo);
      gl.enableVertexAttribArray(0);
      gl.vertexAttribPointer(0, 4, gl.FLOAT, false, PARTICLE_STRIDE * 4, 0);
      gl.vertexAttribDivisor(0, 1);
      gl.enableVertexAttribArray(1);
      gl.vertexAttribPointer(1, 4, gl.FLOAT, false, PARTICLE_STRIDE * 4, 16);
      gl.vertexAttribDivisor(1, 1);
      gl.bindVertexArray(null);
      this.meshes = [];
      this.lineVao = gl.createVertexArray();
      this.lineVbo = gl.createBuffer();
      gl.bindVertexArray(this.lineVao);
      gl.bindBuffer(gl.ARRAY_BUFFER, this.lineVbo);
      gl.enableVertexAttribArray(0);
      gl.vertexAttribPointer(0, 3, gl.FLOAT, false, LINE_STRIDE * 4, 0);
      gl.enableVertexAttribArray(1);
      gl.vertexAttribPointer(1, 4, gl.FLOAT, false, LINE_STRIDE * 4, 12);
      gl.bindVertexArray(null);
      this._nm = new Float32Array(9);
      this._vp = new Float32Array(16);
      this._invVp = new Float32Array(16);
      this.matTexCache = new Map();
      this.stats = { draws: 0, triangles: 0, lines: 0, backend: 'FM RHI WebGL2' };
    }

    _makeGlTex(rgba, size) {
      const gl = this.gl;
      const tex = gl.createTexture();
      gl.bindTexture(gl.TEXTURE_2D, tex);
      gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA, size, size, 0, gl.RGBA, gl.UNSIGNED_BYTE, rgba);
      gl.generateMipmap(gl.TEXTURE_2D);
      gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_S, gl.REPEAT);
      gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_T, gl.REPEAT);
      gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.LINEAR_MIPMAP_LINEAR);
      gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MAG_FILTER, gl.LINEAR);
      return tex;
    }

    _getMaterialTextures(mat) {
      const helpers = global.FMEnvMatHelpers;
      if (!mat || !helpers) return null;
      const gl = this.gl;
      const prev = this.matTexCache.get(mat.id) || null;
      const plan = helpers.viewportMaterialMaps(mat, prev, performance.now());
      if (!plan) return prev && prev.albedo ? prev : null;
      if (prev) [prev.albedo, prev.normal, prev.roughness, prev.metallic, prev.ao].forEach((t) => t && gl.deleteTexture(t));
      const maps = plan.maps;
      delete plan.maps;
      if (maps) {
        plan.albedo = this._makeGlTex(maps.albedo, maps.size);
        plan.normal = this._makeGlTex(maps.normal, maps.size);
        plan.roughness = this._makeGlTex(maps.roughness, maps.size);
        plan.metallic = this._makeGlTex(maps.metallic, maps.size);
        plan.ao = this._makeGlTex(maps.ao, maps.size);
      }
      this.matTexCache.set(mat.id, plan);
      return maps ? plan : null;
    }

    uploadMeshes(meshes) {
      const gl = this.gl;
      for (const m of this.meshes) { gl.deleteVertexArray(m.vao); gl.deleteBuffer(m.vbo); gl.deleteBuffer(m.ibo); }
      this.meshes = meshes.map((m) => {
        const vao = gl.createVertexArray();
        gl.bindVertexArray(vao);
        const vbo = gl.createBuffer();
        gl.bindBuffer(gl.ARRAY_BUFFER, vbo);
        gl.bufferData(gl.ARRAY_BUFFER, m.vertices, gl.STATIC_DRAW);
        gl.enableVertexAttribArray(0);
        gl.vertexAttribPointer(0, 3, gl.FLOAT, false, 24, 0);
        gl.enableVertexAttribArray(1);
        gl.vertexAttribPointer(1, 3, gl.FLOAT, false, 24, 12);
        const ibo = gl.createBuffer();
        gl.bindBuffer(gl.ELEMENT_ARRAY_BUFFER, ibo);
        gl.bufferData(gl.ELEMENT_ARRAY_BUFFER, m.indices, gl.STATIC_DRAW);
        gl.bindVertexArray(null);
        return { name: m.name, vao, vbo, ibo, count: m.indices.length };
      });
    }

    fit() {
      const dpr = Math.min(global.devicePixelRatio || 1, 2);
      const w = Math.max(1, Math.round(this.canvas.clientWidth * dpr));
      const h = Math.max(1, Math.round(this.canvas.clientHeight * dpr));
      if (this.canvas.width !== w || this.canvas.height !== h) { this.canvas.width = w; this.canvas.height = h; }
      return { w, h, dpr };
    }

    _drawSky(cam, env, timeSec) {
      if (!env || !env.enabled || !env.skyEnabled || env.skyPreset === 'studio') return;
      const gl = this.gl;
      const S = this.sky;
      mul4(cam.subarray(16, 32), cam.subarray(0, 16), this._vp);
      inv4(this._vp, this._invVp);
      const helpers = global.FMEnvMatHelpers;
      const sunDir = helpers ? helpers.sunDirectionFromAngles(env.sunElevation, env.sunAzimuth) : [0.45, 0.7, 0.5];
      const z = env.zenithColor || [0.18, 0.42, 0.78];
      const h = env.horizonColor || [0.68, 0.84, 0.96];
      const g = env.groundColor || [0.22, 0.24, 0.28];
      const sc = env.sunColor || [1.0, 0.95, 0.84];

      gl.useProgram(S.p);
      gl.bindVertexArray(this.skyVao);
      gl.disable(gl.DEPTH_TEST);
      gl.depthMask(false);
      gl.disable(gl.CULL_FACE);
      gl.disable(gl.BLEND);
      gl.uniformMatrix4fv(S.u.uInvViewProj, false, this._invVp);
      gl.uniform3f(S.u.uEye, cam[32], cam[33], cam[34]);
      gl.uniform3f(S.u.uZenithColor, z[0], z[1], z[2]);
      gl.uniform3f(S.u.uHorizonColor, h[0], h[1], h[2]);
      gl.uniform3f(S.u.uGroundColor, g[0], g[1], g[2]);
      gl.uniform3f(S.u.uSunDir, sunDir[0], sunDir[1], sunDir[2]);
      gl.uniform3f(S.u.uSunColor, sc[0], sc[1], sc[2]);
      gl.uniform1f(S.u.uSunEnergy, env.sunEnergy ?? 1.6);
      gl.uniform1f(S.u.uRayleigh, env.rayleigh ?? 1.6);
      gl.uniform1f(S.u.uMie, env.mie ?? 0.008);
      gl.uniform1f(S.u.uMieG, env.mieG ?? 0.82);
      gl.uniform1f(S.u.uCloudsEnabled, env.cloudsEnabled ? 1.0 : 0.0);
      gl.uniform1f(S.u.uCloudCoverage, env.cloudCoverage ?? 0.42);
      gl.uniform1f(S.u.uCloudDensity, env.cloudDensity ?? 0.65);
      gl.uniform1f(S.u.uCloudSpeed, env.cloudSpeed ?? 1.0);
      gl.uniform1f(S.u.uTime, timeSec || 0);
      gl.uniform1f(S.u.uExposure, env.exposure ?? 1.08);
      gl.uniform1i(S.u.uTonemapMode, TONEMAP_ID[env.tonemap] ?? 1);
      gl.uniform1f(S.u.uVignette, env.vignette ?? 0);
      gl.uniform1f(S.u.uSkyPresetNight, env.skyPreset === 'night' ? 1.0 : 0.0);
      gl.drawArrays(gl.TRIANGLES, 0, 3);
      gl.bindVertexArray(null);
      gl.depthMask(true);
      gl.enable(gl.DEPTH_TEST);
    }

    // Re-uploads generated meshes (Water3D ocean, procedural nodes) that changed.
    _applyMeshUpdates(updates) {
      const gl = this.gl;
      for (const m of updates) {
        const old = this.meshes[m.index];
        if (old) { gl.deleteVertexArray(old.vao); gl.deleteBuffer(old.vbo); gl.deleteBuffer(old.ibo); }
        const vao = gl.createVertexArray();
        gl.bindVertexArray(vao);
        const vbo = gl.createBuffer();
        gl.bindBuffer(gl.ARRAY_BUFFER, vbo);
        gl.bufferData(gl.ARRAY_BUFFER, m.vertices, gl.DYNAMIC_DRAW);
        gl.enableVertexAttribArray(0);
        gl.vertexAttribPointer(0, 3, gl.FLOAT, false, 24, 0);
        gl.enableVertexAttribArray(1);
        gl.vertexAttribPointer(1, 3, gl.FLOAT, false, 24, 12);
        const ibo = gl.createBuffer();
        gl.bindBuffer(gl.ELEMENT_ARRAY_BUFFER, ibo);
        gl.bufferData(gl.ELEMENT_ARRAY_BUFFER, m.indices, gl.STATIC_DRAW);
        gl.bindVertexArray(null);
        this.meshes[m.index] = { name: m.name, vao, vbo, ibo, count: m.indices.length };
      }
      this.stats.meshUploads = (this.stats.meshUploads || 0) + updates.length;
    }

    draw(frame, rs) {
      const gl = this.gl, cam = frame.camera, s = frame.stream, f = frame.streamF;
      if (frame.meshUpdates && frame.meshUpdates.length) this._applyMeshUpdates(frame.meshUpdates);
      if (cam.length !== CAMERA_FLOATS) throw new Error('camera buffer must be ' + CAMERA_FLOATS + ' floats');
      if (!s || !s.length) throw new Error('empty RHI command stream');
      const env = rs && rs.env ? rs.env : null;
      const gi = (env && env.gi) || { skyFill: [0.30, 0.33, 0.40], groundFill: [0.16, 0.15, 0.14], totalIndirectEnergy: 0.35 };
      const meshNodes = rs && Array.isArray(rs.nodes) ? rs.nodes.filter((n) => n.mesh && !n.gltfPath) : [];
      const matById = new Map();
      if (rs && Array.isArray(rs.materials)) for (const mat of rs.materials) matById.set(mat.id, mat);

      const M = this.mesh, L = this.line;
      let prog = null, kind = -1, mesh = null, tris = 0, draws = 0, meshDraws = 0, lineVerts = 0, particles = 0, particlesBound = false, i = 0;
      const need = (n, op) => { if (i + n > s.length) throw new Error('RHI stream truncated in op ' + op + ' at word ' + (i - 1)); };
      while (i < s.length) {
        const op = s[i++];
        switch (op) {
          case OP.BEGIN: break;
          case OP.END:
            gl.depthMask(true); gl.enable(gl.DEPTH_TEST); gl.disable(gl.BLEND); gl.bindVertexArray(null);
            break;
          case OP.CLEAR:
            need(4, op);
            gl.clearColor(f[i], f[i + 1], f[i + 2], f[i + 3]); i += 4;
            gl.depthMask(true);
            gl.clear(gl.COLOR_BUFFER_BIT | gl.DEPTH_BUFFER_BIT);
            this._drawSky(cam, env, rs ? rs.timeSec : 0);
            break;
          case OP.VIEWPORT:
            need(4, op);
            gl.viewport(f[i], f[i + 1], f[i + 2], f[i + 3]); i += 4;
            break;
          case OP.PIPELINE: {
            need(1, op);
            kind = s[i++];
            mesh = null;
            particlesBound = false;
            if (kind === 0) {
              prog = M; gl.useProgram(M.p);
              gl.enable(gl.DEPTH_TEST); gl.depthFunc(gl.LEQUAL); gl.depthMask(true); gl.disable(gl.BLEND);
              gl.disable(gl.CULL_FACE);
              gl.uniform3f(M.u.uLightDir, cam[36], cam[37], cam[38]);
              gl.uniform3f(M.u.uLightColor, cam[40], cam[41], cam[42]);
              gl.uniform1f(M.u.uEnergy, cam[39]);
              gl.uniform3f(M.u.uEye, cam[32], cam[33], cam[34]);
              gl.uniform3f(M.u.uSkyFill, gi.skyFill[0], gi.skyFill[1], gi.skyFill[2]);
              gl.uniform3f(M.u.uGroundFill, gi.groundFill[0], gi.groundFill[1], gi.groundFill[2]);
              const zc = (env && env.zenithColor) || [0.22, 0.42, 0.75], hc = (env && env.horizonColor) || [0.62, 0.72, 0.84];
              gl.uniform3f(M.u.uSkyZenith, zc[0], zc[1], zc[2]);
              gl.uniform3f(M.u.uSkyHorizon, hc[0], hc[1], hc[2]);
              gl.uniform1f(M.u.uGiIndirect, gi.totalIndirectEnergy ?? 0.35);
              const fc = (env && env.fogColor) || [0.55, 0.65, 0.78];
              gl.uniform3f(M.u.uFogColor, fc[0], fc[1], fc[2]);
              gl.uniform1f(M.u.uFogDensity, env && env.enabled ? (env.fogDensity || 0) : 0);
              gl.uniform1f(M.u.uExposure, env && env.enabled ? (env.exposure ?? 1.08) : 1.08);
              gl.uniform1i(M.u.uTonemapMode, env && env.enabled ? (TONEMAP_ID[env.tonemap] ?? 1) : 1);
              gl.uniform1f(M.u.uVignette, env && env.enabled ? (env.vignette || 0) : 0);
              gl.uniform1f(M.u.uHasTex, 0.0);
              gl.uniform1i(M.u.uAlbedoTex, 0);
              gl.uniform1i(M.u.uNormalTex, 1);
              gl.uniform1i(M.u.uRoughTex, 2);
              gl.uniform1i(M.u.uMetalTex, 3);
              gl.uniform1i(M.u.uAoTex, 4);
            } else if (kind === 1 || kind === 2) {
              prog = L; gl.useProgram(L.p);
              gl.enable(gl.BLEND); gl.blendFunc(gl.SRC_ALPHA, gl.ONE_MINUS_SRC_ALPHA);
              if (kind === 1) { gl.enable(gl.DEPTH_TEST); gl.depthMask(false); } else { gl.disable(gl.DEPTH_TEST); }
            } else if (kind === 3) {
              const P = this.particle;
              prog = P; gl.useProgram(P.p);
              gl.enable(gl.DEPTH_TEST); gl.depthFunc(gl.LEQUAL); gl.depthMask(true); gl.disable(gl.BLEND);
              gl.disable(gl.CULL_FACE);
              const view = cam.subarray(0, 16);
              gl.uniformMatrix4fv(P.u.uView, false, view);
              gl.uniformMatrix4fv(P.u.uProj, false, cam.subarray(16, 32));
              // light direction (world, towards the light) -> view space
              const lx = cam[36], ly = cam[37], lz = cam[38];
              gl.uniform3f(P.u.uLightDirV, view[0] * lx + view[4] * ly + view[8] * lz,
                view[1] * lx + view[5] * ly + view[9] * lz, view[2] * lx + view[6] * ly + view[10] * lz);
              gl.uniform3f(P.u.uLightColor, cam[40], cam[41], cam[42]);
              gl.uniform1f(P.u.uEnergy, cam[39]);
            } else throw new Error('RHI stream: unknown pipeline kind ' + kind);
            break;
          }
          case OP.VIEW_PROJ:
            need(16, op);
            if (!prog) throw new Error('RHI stream: VIEW_PROJ before PIPELINE');
            gl.uniformMatrix4fv(prog.u.uViewProj, false, f.subarray(i, i + 16)); i += 16;
            break;
          case OP.MATERIAL:
            need(4, op);
            gl.uniform4f(M.u.uColor, f[i], f[i + 1], f[i + 2], f[i + 3]); i += 4;
            break;
          case OP.VERTEX_BUF: {
            need(3, op);
            const slot = s[i], id = s[i + 1], off = s[i + 2]; i += 3;
            if (slot === 0 && id >= BUF.MESH_VB && id < BUF.MESH_IB) {
              mesh = this.meshes[id - BUF.MESH_VB];
              if (!mesh) throw new Error('RHI stream references unknown mesh vertex buffer ' + (id - BUF.MESH_VB));
              gl.bindVertexArray(mesh.vao);
            } else if (slot === 0 && (id === BUF.LINES || id === BUF.OVERLAY)) {
              const data = id === BUF.LINES ? frame.lines : frame.overlay;
              gl.bindVertexArray(this.lineVao);
              gl.bindBuffer(gl.ARRAY_BUFFER, this.lineVbo);
              gl.bufferData(gl.ARRAY_BUFFER, data, gl.STREAM_DRAW);
            } else if (slot === 0 && id === BUF.PARTICLES) {
              if (kind !== 3) throw new Error('RHI stream: particle buffer bound outside the particle pipeline');
              if (!frame.particles) throw new Error('RHI stream references particles but the frame has no particle buffer');
              gl.bindVertexArray(this.particleVao);
              gl.bindBuffer(gl.ARRAY_BUFFER, this.particleVbo);
              gl.bufferData(gl.ARRAY_BUFFER, frame.particles, gl.STREAM_DRAW);
              particlesBound = true;
            } else if (slot === 1 && id === BUF.DRAWS) {
              const o = off / 4;
              if (o + DRAW_STRIDE > frame.draws.length) throw new Error('RHI stream draw-record offset ' + off + ' out of range');
              const model = frame.draws.subarray(o, o + 16);
              gl.uniformMatrix4fv(M.u.uModel, false, model);
              gl.uniformMatrix3fv(M.u.uNormalMat, false, normalMat(model, this._nm));
              gl.uniform1f(M.u.uSelected, frame.draws[o + 21]);
              gl.uniform1f(M.u.uUnshaded, frame.draws[o + 22]);
              const drawIdx = Math.floor(o / DRAW_STRIDE);
              const node = meshNodes[drawIdx];
              // C++ draw record slot 23 = 1 + index into the editor's material list.
              const matSlot = frame.draws[o + 23] | 0;
              const mat = matSlot > 0 && rs && Array.isArray(rs.materials) && rs.materials[matSlot - 1]
                ? rs.materials[matSlot - 1]
                : (node && node.materialId ? matById.get(node.materialId) : null);
              const texSet = mat ? this._getMaterialTextures(mat) : null;
              if (texSet) {
                gl.uniform1f(M.u.uHasTex, 1.0);
                gl.uniform1f(M.u.uUvScale, texSet.engine ? 1.0 : (mat.uvScale || 1.0));
                gl.uniform1f(M.u.uNormalStrength, mat.normalStrength ?? 1.0);
                gl.uniform1f(M.u.uAoStrength, mat.aoStrength ?? 1.0);
                const em = mat.emissive || [0, 0, 0];
                const ee = mat.emissiveEnergy || 0;
                gl.uniform3f(M.u.uEmissive, em[0] * ee, em[1] * ee, em[2] * ee);
                gl.activeTexture(gl.TEXTURE0); gl.bindTexture(gl.TEXTURE_2D, texSet.albedo);
                gl.activeTexture(gl.TEXTURE1); gl.bindTexture(gl.TEXTURE_2D, texSet.normal);
                gl.activeTexture(gl.TEXTURE2); gl.bindTexture(gl.TEXTURE_2D, texSet.roughness);
                gl.activeTexture(gl.TEXTURE3); gl.bindTexture(gl.TEXTURE_2D, texSet.metallic);
                gl.activeTexture(gl.TEXTURE4); gl.bindTexture(gl.TEXTURE_2D, texSet.ao);
              } else {
                gl.uniform1f(M.u.uHasTex, 0.0);
                gl.uniform3f(M.u.uEmissive, 0, 0, 0);
              }
            } else throw new Error('RHI stream: unsupported vertex buffer slot ' + slot + ' id ' + id);
            break;
          }
          case OP.INDEX_BUF: {
            need(1, op);
            const id = s[i++];
            if (!mesh || id !== BUF.MESH_IB + this.meshes.indexOf(mesh)) throw new Error('RHI stream: index buffer ' + id + ' does not match the bound mesh');
            break;
          }
          case OP.DRAW: {
            need(2, op);
            const n = s[i], inst = s[i + 1]; i += 2;
            if (particlesBound) {
              if (n !== 4) throw new Error('RHI stream: particle draws must use 4 vertices per instance (got ' + n + ')');
              if (inst * PARTICLE_STRIDE > frame.particles.length) throw new Error('RHI stream: particle draw of ' + inst + ' instances exceeds the particle buffer');
              gl.drawArraysInstanced(gl.TRIANGLE_STRIP, 0, 4, inst);
              particles += inst; draws++;
              break;
            }
            if (inst !== 1) throw new Error('RHI stream: instanced line draws are not supported');
            gl.drawArrays(gl.LINES, 0, n);
            lineVerts += n; draws++;
            break;
          }
          case OP.DRAW_INDEXED: {
            need(4, op);
            const n = s[i], inst = s[i + 1], first = s[i + 2], base = s[i + 3]; i += 4;
            if (!mesh) throw new Error('RHI stream: DRAW_INDEXED without a mesh vertex buffer');
            if (inst !== 1 || base !== 0) throw new Error('RHI stream: instancing / baseVertex are not supported by WebGL2 here');
            gl.drawElements(gl.TRIANGLES, n, gl.UNSIGNED_INT, first * 4);
            tris += n / 3; draws++; meshDraws++;
            break;
          }
          case OP.UNSUPPORTED:
            need(1, op);
            throw new Error('RHI call not implemented by the WebGL2 executor: ' + (UNSUPPORTED_NAMES[s[i]] || s[i]));
          default:
            throw new Error('RHI stream: unknown op ' + op + ' at word ' + (i - 1));
        }
      }
      const label = env && env.enabled
        ? 'FM RHI WebGL2 (' + (env.skyPreset || 'sky') + ' + ' + (env.giMode || 'gi') + ')'
        : 'FM RHI WebGL2 (Studio)';
      this.stats = { draws: meshDraws, triangles: tris, lines: lineVerts / 2, particles, glDraws: draws, words: s.length, backend: label };
    }

    dispose() {
      const gl = this.gl;
      for (const v of this.matTexCache.values()) {
        [v.albedo, v.normal, v.roughness, v.metallic, v.ao].forEach((t) => t && gl.deleteTexture(t));
      }
      this.matTexCache.clear();
    }
  }

  global.FMRenderer = { Renderer, CAMERA_FLOATS, DRAW_STRIDE, LINE_STRIDE, PARTICLE_STRIDE, OP, BUF, mul4, normalMat };
})(typeof window !== 'undefined' ? window : globalThis);
