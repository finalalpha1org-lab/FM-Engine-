import{a as o,b as p}from"./chunk-WILWGC6A.js";import{a as i,b as c}from"./chunk-PCF5QX6Z.js";import{a,b as S}from"./chunk-7KGGRLVW.js";import{a as t,b as d}from"./chunk-MWW4NE5K.js";import{a as e,b as m}from"./chunk-4GOEMLPW.js";import{b as f}from"./chunk-OGCPYIWW.js";var n,l,s,T,u=f(()=>{m();S();c();d();p();n="outlinePixelShader",l=`uniform color: vec4f;
#ifdef ALPHATEST
varying vUV: vec2f;var diffuseSamplerSampler: sampler;var diffuseSampler: texture_2d<f32>;
#endif
#include<clipPlaneFragmentDeclaration>
#include<logDepthDeclaration>
#define CUSTOM_FRAGMENT_DEFINITIONS
@fragment
fn main(input: FragmentInputs)->FragmentOutputs {
#define CUSTOM_FRAGMENT_MAIN_BEGIN
#include<clipPlaneFragment>
#ifdef ALPHATEST
if (textureSample(diffuseSampler,diffuseSamplerSampler,fragmentInputs.vUV).a<0.4) {discard;}
#endif
#include<logDepthFragment>
fragmentOutputs.color=uniforms.color;
#define CUSTOM_FRAGMENT_MAIN_END
}`;e.ShadersStoreWGSL[n]||(e.ShadersStoreWGSL[n]=l);s=[a,i,t,o];for(let r of s)e.IncludesShadersStoreWGSL[r.name]||(e.IncludesShadersStoreWGSL[r.name]=r.shader);T={name:n,shader:l}});export{T as a,u as b};
