import{a as o,b as f,c as a,d as s}from"./chunk-W5PAQIDM.js";import{a as t,b as p}from"./chunk-X5R6DFZT.js";import{a as i,b as l}from"./chunk-FU2YAVL3.js";import{a as r,b as m}from"./chunk-4GOEMLPW.js";import{b as c}from"./chunk-OGCPYIWW.js";var n,u,S,L,d=c(()=>{m();l();f();p();s();n="hdrFilteringPixelShader",u=`#include<helperFunctions>
#include<importanceSampling>
#include<pbrBRDFFunctions>
#include<hdrFilteringFunctions>
uniform alphaG: f32;var inputTextureSampler: sampler;var inputTexture: texture_cube<f32>;uniform vFilteringInfo: vec2f;uniform hdrScale: f32;varying direction: vec3f;@fragment
fn main(input: FragmentInputs)->FragmentOutputs {var color: vec3f=radiance(uniforms.alphaG,inputTexture,inputTextureSampler,input.direction,uniforms.vFilteringInfo);fragmentOutputs.color= vec4f(color*uniforms.hdrScale,1.0);}`;r.ShadersStoreWGSL[n]||(r.ShadersStoreWGSL[n]=u);S=[i,o,t,a];for(let e of S)r.IncludesShadersStoreWGSL[e.name]||(r.IncludesShadersStoreWGSL[e.name]=e.shader);L={name:n,shader:u}});export{L as a,d as b};
