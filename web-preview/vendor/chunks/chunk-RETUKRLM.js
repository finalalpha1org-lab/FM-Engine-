import{a as e,b as t}from"./chunk-4GOEMLPW.js";import{b as i}from"./chunk-OGCPYIWW.js";var r,f,S,a=i(()=>{t();r="volumetricLightScatteringPassPixelShader",f=`#if defined(ALPHATEST) || defined(NEED_UV)
varying vUV: vec2f;
#endif
#if defined(ALPHATEST)
var diffuseSamplerSampler: sampler;var diffuseSampler: texture_2d<f32>;
#endif
#define CUSTOM_FRAGMENT_DEFINITIONS
@fragment
fn main(input: FragmentInputs)->FragmentOutputs {
#if defined(ALPHATEST)
let diffuseColor: vec4f=textureSample(diffuseSampler,diffuseSamplerSampler,input.vUV);if (diffuseColor.a<0.4) {discard;}
#endif
fragmentOutputs.color=vec4f(0.0,0.0,0.0,1.0);}
`;e.ShadersStoreWGSL[r]||(e.ShadersStoreWGSL[r]=f);S={name:r,shader:f}});export{S as a,a as b};
