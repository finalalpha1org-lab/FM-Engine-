import{a as e,b as n}from"./chunk-4GOEMLPW.js";import{b as i}from"./chunk-OGCPYIWW.js";var t,r,a,o=i(()=>{n();t="meshUVSpaceRendererFinaliserVertexShader",r=`attribute position: vec3f;attribute uv: vec2f;uniform worldViewProjection: mat4x4f;varying vUV: vec2f;@vertex
fn main(input : VertexInputs)->FragmentInputs {vertexOutputs.position=uniforms.worldViewProjection* vec4f(vertexInputs.position,1.0);vertexOutputs.positionvUV=vertexInputs.uv;}
`;e.ShadersStoreWGSL[t]||(e.ShadersStoreWGSL[t]=r);a={name:t,shader:r}});export{a,o as b};
