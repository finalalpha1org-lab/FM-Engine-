import{a as d,b as s}from"./chunk-JBFYFZRK.js";import{a as c,b as M}from"./chunk-XIMM3SVS.js";import{a as p,b as S}from"./chunk-27AJIYRJ.js";import{a as o,b as u}from"./chunk-7KGGRLVW.js";import{a as f,b as A}from"./chunk-MWW4NE5K.js";import{a,b as n}from"./chunk-4GOEMLPW.js";import{b as t}from"./chunk-OGCPYIWW.js";var r,m,l,h=t(()=>{n();S();s();r="shadowMapFragmentExtraDeclaration",m=`#if SM_FLOAT==0
#include<packingFunctions>
#endif
#if SM_SOFTTRANSPARENTSHADOW==1
#include<bayerDitherFunctions>
uniform softTransparentShadowSM: vec2f;
#endif
varying vDepthMetricSM: f32;
#if SM_USEDISTANCE==1
uniform lightDataSM: vec3f;varying vPositionWSM: vec3f;
#endif
uniform biasAndScaleSM: vec3f;uniform depthValuesSM: vec2f;
#if defined(SM_DEPTHCLAMP) && SM_DEPTHCLAMP==1
varying zSM: f32;
#endif
`;a.IncludesShadersStoreWGSL[r]||(a.IncludesShadersStoreWGSL[r]=m);l={name:r,shader:m}});var i,T,F,O,L=t(()=>{n();S();s();h();u();A();M();i="shadowMapPixelShader",T=`#include<shadowMapFragmentExtraDeclaration>
#ifdef ALPHATEXTURE
varying vUV: vec2f;var diffuseSamplerSampler: sampler;var diffuseSampler: texture_2d<f32>;
#endif
#ifdef ALPHATESTFACTOR
uniform alphaTestFactor: f32;
#endif
#include<clipPlaneFragmentDeclaration>
#define CUSTOM_FRAGMENT_DEFINITIONS
@fragment
fn main(input: FragmentInputs)->FragmentOutputs {
#include<clipPlaneFragment>
#ifdef ALPHATEXTURE
var opacityMap: vec4f=textureSample(diffuseSampler,diffuseSamplerSampler,fragmentInputs.vUV);
#ifdef ALPHAFROMRED
var alphaFromAlphaTexture: f32=opacityMap.r;
#else
var alphaFromAlphaTexture: f32=opacityMap.a;
#endif
#if SM_SOFTTRANSPARENTSHADOW==1
if (uniforms.softTransparentShadowSM.y==1.0) {opacityMap=vec4f(opacityMap.rgb* vec3f(0.3,0.59,0.11),opacityMap.a);alphaFromAlphaTexture=opacityMap.x+opacityMap.y+opacityMap.z;}
#endif
#ifdef ALPHATESTVALUE
#ifdef ALPHATESTFACTOR
if (alphaFromAlphaTexture*uniforms.alphaTestFactor<ALPHATESTVALUE) {discard;}
#else
if (alphaFromAlphaTexture<ALPHATESTVALUE) {discard;}
#endif
#endif
#endif
#if SM_SOFTTRANSPARENTSHADOW==1
#ifdef ALPHATEXTURE
if ((bayerDither8(floor(((fragmentInputs.position.xy)%(8.0)))))/64.0>=uniforms.softTransparentShadowSM.x*alphaFromAlphaTexture) {discard;}
#else
if ((bayerDither8(floor(((fragmentInputs.position.xy)%(8.0)))))/64.0>=uniforms.softTransparentShadowSM.x) {discard;} 
#endif
#endif
#include<shadowMapFragment>
}`;a.ShadersStoreWGSL[i]||(a.ShadersStoreWGSL[i]=T);F=[p,d,l,o,f,c];for(let e of F)a.IncludesShadersStoreWGSL[e.name]||(a.IncludesShadersStoreWGSL[e.name]=e.shader);O={name:i,shader:T}});export{O as a,L as b};
