import{a as n,b as m}from"./chunk-FU2YAVL3.js";import{a as e,b as o}from"./chunk-4GOEMLPW.js";import{b as S}from"./chunk-OGCPYIWW.js";var t,a,s,l,d=S(()=>{o();m();t="rgbdEncodePixelShader",a=`varying vUV: vec2f;var textureSamplerSampler: sampler;var textureSampler: texture_2d<f32>;
#include<helperFunctions>
#define CUSTOM_FRAGMENT_DEFINITIONS
@fragment
fn main(input: FragmentInputs)->FragmentOutputs {fragmentOutputs.color=toRGBD(textureSample(textureSampler,textureSamplerSampler,input.vUV).rgb);}`;e.ShadersStoreWGSL[t]||(e.ShadersStoreWGSL[t]=a);s=[n];for(let r of s)e.IncludesShadersStoreWGSL[r.name]||(e.IncludesShadersStoreWGSL[r.name]=r.shader);l={name:t,shader:a}});export{l as a,d as b};
