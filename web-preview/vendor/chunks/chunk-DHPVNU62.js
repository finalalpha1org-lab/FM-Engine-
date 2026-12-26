import{a,b as m}from"./chunk-FU2YAVL3.js";import{a as e,b as o}from"./chunk-4GOEMLPW.js";import{b as S}from"./chunk-OGCPYIWW.js";var t,n,s,c,d=S(()=>{o();m();t="rgbdDecodePixelShader",n=`varying vUV: vec2f;var textureSamplerSampler: sampler;var textureSampler: texture_2d<f32>;
#include<helperFunctions>
#define CUSTOM_FRAGMENT_DEFINITIONS
@fragment
fn main(input: FragmentInputs)->FragmentOutputs {fragmentOutputs.color=vec4f(fromRGBD(textureSample(textureSampler,textureSamplerSampler,input.vUV)),1.0);}`;e.ShadersStoreWGSL[t]||(e.ShadersStoreWGSL[t]=n);s=[a];for(let r of s)e.IncludesShadersStoreWGSL[r.name]||(e.IncludesShadersStoreWGSL[r.name]=r.shader);c={name:t,shader:n}});export{c as a,d as b};
