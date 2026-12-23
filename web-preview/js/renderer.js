/**
 * FM Engine — WebGL2 Multi-Entity Renderer
 * Receives model/view/proj matrices from the C++ Wasm engine bridge and
 * renders all entities (boxes from the physics simulation) with
 * Blinn-Phong shading, tone mapping, and gamma correction.
 */

// ==========================================================================
// Shaders
// ==========================================================================

const VERT_SHADER = `#version 300 es
precision highp float;
layout(location = 0) in vec3 a_position;
layout(location = 1) in vec3 a_normal;
uniform mat4 u_model;
uniform mat4 u_view;
uniform mat4 u_proj;
out vec3 v_normal;
out vec3 v_worldPos;
void main() {
    vec4 worldPos = u_model * vec4(a_position, 1.0);
    v_worldPos = worldPos.xyz;
    v_normal = mat3(u_model) * a_normal;
    gl_Position = u_proj * u_view * worldPos;
}
`;

const FRAG_SHADER = `#version 300 es
precision highp float;
in vec3 v_normal;
in vec3 v_worldPos;
uniform vec3 u_lightDir;
uniform vec3 u_lightColor;
uniform vec3 u_ambientColor;
uniform vec3 u_cameraPos;
uniform vec3 u_baseColor;
out vec4 fragColor;
void main() {
    vec3 normal = normalize(v_normal);
    vec3 lightDir = normalize(u_lightDir);
    float diff = max(dot(normal, lightDir), 0.0);
    vec3 viewDir = normalize(u_cameraPos - v_worldPos);
    vec3 halfDir = normalize(lightDir + viewDir);
    float spec = pow(max(dot(normal, halfDir), 0.0), 32.0);
    vec3 ambient = u_ambientColor * u_baseColor;
    vec3 diffuse = u_lightColor * u_baseColor * diff;
    vec3 specular = u_lightColor * spec * 0.5;
    vec3 color = ambient + diffuse + specular;
    color = color / (vec3(1.0) + color);
    color = pow(color, vec3(1.0 / 2.2));
    fragColor = vec4(color, 1.0);
}
`;

// ==========================================================================
// Fallback matrix math (JS, used when Wasm is not built)
// ==========================================================================

function mat4Identity() {
    return new Float32Array([1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1]);
}

function mat4Perspective(fov, aspect, near, far) {
    const f = 1.0 / Math.tan(fov / 2);
    const nf = 1 / (near - far);
    return new Float32Array([
        f / aspect, 0, 0, 0,
        0, f, 0, 0,
        0, 0, (far + near) * nf, -1,
        0, 0, 2 * far * near * nf, 0
    ]);
}

function mat4LookAt(eye, target, up) {
    const z = normalize3([eye[0]-target[0], eye[1]-target[1], eye[2]-target[2]]);
    const x = normalize3(cross3(up, z));
    const y = cross3(z, x);
    return new Float32Array([
        x[0], y[0], z[0], 0,
        x[1], y[1], z[1], 0,
        x[2], y[2], z[2], 0,
        -dot3(x, eye), -dot3(y, eye), -dot3(z, eye), 1
    ]);
}

function mat4Mul(a, b) {
    const out = new Float32Array(16);
    for (let i = 0; i < 4; i++)
        for (let j = 0; j < 4; j++)
            out[j*4+i] = a[i]*b[j*4] + a[i+4]*b[j*4+1] + a[i+8]*b[j*4+2] + a[i+12]*b[j*4+3];
    return out;
}

function mat4Translation(x, y, z) {
    return new Float32Array([
        1, 0, 0, 0,
        0, 1, 0, 0,
        0, 0, 1, 0,
        x, y, z, 1
    ]);
}

function mat4Scale(x, y, z) {
    return new Float32Array([
        x, 0, 0, 0,
        0, y, 0, 0,
        0, 0, z, 0,
        0, 0, 0, 1
    ]);
}

function mat4RotationX(angle) {
    const c = Math.cos(angle), s = Math.sin(angle);
    return new Float32Array([
        1, 0, 0, 0,
        0, c, s, 0,
        0, -s, c, 0,
        0, 0, 0, 1
    ]);
}

function mat4RotationY(angle) {
    const c = Math.cos(angle), s = Math.sin(angle);
    return new Float32Array([
        c, 0, -s, 0,
        0, 1, 0, 0,
        s, 0, c, 0,
        0, 0, 0, 1
    ]);
}

function mat4RotationZ(angle) {
    const c = Math.cos(angle), s = Math.sin(angle);
    return new Float32Array([
        c, s, 0, 0,
        -s, c, 0, 0,
        0, 0, 1, 0,
        0, 0, 0, 1
    ]);
}

export function composeTransform(position, rotation, scale) {
    const rx = mat4RotationX(rotation[0]);
    const ry = mat4RotationY(rotation[1]);
    const rz = mat4RotationZ(rotation[2]);
    return mat4Mul(
        mat4Translation(position[0], position[1], position[2]),
        mat4Mul(rz, mat4Mul(ry, mat4Mul(rx, mat4Scale(scale[0], scale[1], scale[2]))))
    );
}

function normalize3(v) {
    const len = Math.sqrt(v[0]*v[0]+v[1]*v[1]+v[2]*v[2]);
    return len > 0.001 ? [v[0]/len, v[1]/len, v[2]/len] : [0,0,0];
}
function cross3(a, b) {
    return [a[1]*b[2]-a[2]*b[1], a[2]*b[0]-a[0]*b[2], a[0]*b[1]-a[1]*b[0]];
}
function dot3(a, b) { return a[0]*b[0]+a[1]*b[1]+a[2]*b[2]; }

// ==========================================================================
// Cube geometry
// ==========================================================================

function createCubeGeometry() {
    const positions = [];
    const normals = [];
    const faces = [
        { n: [ 0,  0,  1], v: [[-1,-1, 1],[ 1,-1, 1],[ 1, 1, 1],[-1, 1, 1]] },
        { n: [ 0,  0, -1], v: [[ 1,-1,-1],[-1,-1,-1],[-1, 1,-1],[ 1, 1,-1]] },
        { n: [ 1,  0,  0], v: [[ 1,-1, 1],[ 1,-1,-1],[ 1, 1,-1],[ 1, 1, 1]] },
        { n: [-1,  0,  0], v: [[-1,-1,-1],[-1,-1, 1],[-1, 1, 1],[-1, 1,-1]] },
        { n: [ 0,  1,  0], v: [[-1, 1, 1],[ 1, 1, 1],[ 1, 1,-1],[-1, 1,-1]] },
        { n: [ 0, -1,  0], v: [[-1,-1,-1],[ 1,-1,-1],[ 1,-1, 1],[-1,-1, 1]] },
    ];
    for (const face of faces) {
        for (const v of face.v) {
            positions.push(v[0], v[1], v[2]);
            normals.push(face.n[0], face.n[1], face.n[2]);
        }
    }
    const indices = [];
    for (let i = 0; i < 6; i++) {
        const off = i * 4;
        indices.push(off, off+1, off+2, off, off+2, off+3);
    }
    return { positions: new Float32Array(positions), normals: new Float32Array(normals), indices: new Uint16Array(indices) };
}

// ==========================================================================
// Renderer
// ==========================================================================

export class EngineRenderer {
    constructor(gl) {
        this.gl = gl;
        this.rotationX = 0.3;
        this.rotationY = 0;
        this.zoomLevel = 8.0;
        this.time = 0;
        this._program = null;
        this._vbo = null;
        this._ebo = null;
        this._uniforms = {};
        this._entityCount = 0;
    }

    init() {
        const gl = this.gl;
        const vs = this._compileShader(gl.VERTEX_SHADER, VERT_SHADER);
        const fs = this._compileShader(gl.FRAGMENT_SHADER, FRAG_SHADER);
        if (!vs || !fs) return false;

        const program = gl.createProgram();
        gl.attachShader(program, vs);
        gl.attachShader(program, fs);
        gl.linkProgram(program);
        if (!gl.getProgramParameter(program, gl.LINK_STATUS)) {
            console.error('Program link error:', gl.getProgramInfoLog(program));
            return false;
        }
        this._program = program;

        const geom = createCubeGeometry();
        this._vbo = gl.createBuffer();
        gl.bindBuffer(gl.ARRAY_BUFFER, this._vbo);
        const interleaved = new Float32Array(geom.positions.length * 2);
        for (let i = 0; i < geom.positions.length / 3; i++) {
            interleaved[i*6+0] = geom.positions[i*3+0];
            interleaved[i*6+1] = geom.positions[i*3+1];
            interleaved[i*6+2] = geom.positions[i*3+2];
            interleaved[i*6+3] = geom.normals[i*3+0];
            interleaved[i*6+4] = geom.normals[i*3+1];
            interleaved[i*6+5] = geom.normals[i*3+2];
        }
        gl.bufferData(gl.ARRAY_BUFFER, interleaved, gl.STATIC_DRAW);

        this._ebo = gl.createBuffer();
        gl.bindBuffer(gl.ELEMENT_ARRAY_BUFFER, this._ebo);
        gl.bufferData(gl.ELEMENT_ARRAY_BUFFER, geom.indices, gl.STATIC_DRAW);

        this._uniforms = {
            model: gl.getUniformLocation(program, 'u_model'),
            view: gl.getUniformLocation(program, 'u_view'),
            proj: gl.getUniformLocation(program, 'u_proj'),
            lightDir: gl.getUniformLocation(program, 'u_lightDir'),
            lightColor: gl.getUniformLocation(program, 'u_lightColor'),
            ambientColor: gl.getUniformLocation(program, 'u_ambientColor'),
            cameraPos: gl.getUniformLocation(program, 'u_cameraPos'),
            baseColor: gl.getUniformLocation(program, 'u_baseColor'),
        };

        gl.enable(gl.DEPTH_TEST);
        gl.enable(gl.CULL_FACE);
        gl.cullFace(gl.BACK);
        gl.clearColor(0.05, 0.05, 0.07, 1.0);

        return true;
    }

    _compileShader(type, src) {
        const gl = this.gl;
        const shader = gl.createShader(type);
        gl.shaderSource(shader, src);
        gl.compileShader(shader);
        if (!gl.getShaderParameter(shader, gl.COMPILE_STATUS)) {
            console.error('Shader compile error:', gl.getShaderInfoLog(shader));
            gl.deleteShader(shader);
            return null;
        }
        return shader;
    }

    setEntityCount(count) {
        this._entityCount = count;
    }

    // JS fallback state
    rotate(dx, dy) {
        this.rotationY += dx;
        this.rotationX += dy;
    }
    zoom(factor) {
        this.zoomLevel *= factor;
        this.zoomLevel = Math.max(2.0, Math.min(50, this.zoomLevel));
    }
    update(dt) {
        this.time += dt;
        this.rotationY += dt * 0.2;
    }

    render(view, proj, camPos, modelMatrices) {
        const gl = this.gl;
        if (!this._program) return { triangles: 0, drawCalls: 0 };

        gl.clear(gl.COLOR_BUFFER_BIT | gl.DEPTH_BUFFER_BIT);
        gl.useProgram(this._program);

        gl.bindBuffer(gl.ARRAY_BUFFER, this._vbo);
        const stride = 6 * 4;
        gl.enableVertexAttribArray(0);
        gl.vertexAttribPointer(0, 3, gl.FLOAT, false, stride, 0);
        gl.enableVertexAttribArray(1);
        gl.vertexAttribPointer(1, 3, gl.FLOAT, false, stride, 3 * 4);
        gl.bindBuffer(gl.ELEMENT_ARRAY_BUFFER, this._ebo);

        gl.uniformMatrix4fv(this._uniforms.view, false, view);
        gl.uniformMatrix4fv(this._uniforms.proj, false, proj);

        gl.uniform3f(this._uniforms.lightDir, 0.5, -0.7, 0.5);
        gl.uniform3f(this._uniforms.lightColor, 1.0, 0.97, 0.92);
        gl.uniform3f(this._uniforms.ambientColor, 0.12, 0.15, 0.22);
        gl.uniform3f(this._uniforms.cameraPos, camPos[0], camPos[1], camPos[2]);

        const matrices = modelMatrices || [];
        let triangles = 0;
        let drawCalls = 0;
        const baseColors = [
            [0.3, 0.5, 0.9],
            [0.9, 0.4, 0.4],
            [0.4, 0.9, 0.5],
            [0.9, 0.8, 0.3],
            [0.7, 0.4, 0.9],
        ];

        for (let i = 0; i < matrices.length; i++) {
            const m = matrices[i];
            gl.uniformMatrix4fv(this._uniforms.model, false, m);
            const color = baseColors[i % baseColors.length];
            gl.uniform3f(this._uniforms.baseColor, color[0], color[1], color[2]);
            gl.drawElements(gl.TRIANGLES, 36, gl.UNSIGNED_SHORT, 0);
            triangles += 12;
            drawCalls++;
        }

        return { triangles, drawCalls };
    }

    // JS fallback: generate simple matrix array (cubes in a row on the ground)
    getFallbackMatrices(count) {
        const mats = [];
        for (let i = 0; i < count; i++) {
            const x = (i - Math.floor(count / 2)) * 2.0;
            const y = 0.5;
            mats.push(mat4Translation(x, y, 0));
        }
        return mats;
    }

    getFallbackView(aspect) {
        const camPos = [0, 0, this.zoomLevel];
        return {
            view: mat4LookAt(camPos, [0, 0, 0], [0, 1, 0]),
            proj: mat4Perspective(Math.PI / 4, aspect, 0.1, 100),
            camPos,
        };
    }
}
