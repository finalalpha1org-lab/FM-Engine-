import{a as c,b as S}from"./chunk-YVDRAQE5.js";import{a as l,b as F}from"./chunk-CBEUV666.js";import{a as f,b as p}from"./chunk-DGLOWEVA.js";import{a as n,b as A}from"./chunk-GBGSWOFO.js";import{a as d,b as M}from"./chunk-W2HWRFCM.js";import{a,b as t}from"./chunk-4GOEMLPW.js";import{b as o}from"./chunk-OGCPYIWW.js";var r,s,m,h=o(()=>{t();p();S();r="shadowMapFragmentExtraDeclaration",s=`#if SM_FLOAT==0
#include<packingFunctions>
#endif
#if SM_SOFTTRANSPARENTSHADOW==1
#include<bayerDitherFunctions>
uniform vec2 softTransparentShadowSM;
#endif
varying float vDepthMetricSM;
#if SM_USEDISTANCE==1
uniform vec3 lightDataSM;varying vec3 vPositionWSM;
#endif
uniform vec3 biasAndScaleSM;uniform vec2 depthValuesSM;
#if defined(SM_DEPTHCLAMP) && SM_DEPTHCLAMP==1
varying float zSM;
#endif
`;a.IncludesShadersStore[r]||(a.IncludesShadersStore[r]=s);m={name:r,shader:s}});var i,T,u,_,E=o(()=>{t();p();S();h();A();M();F();i="shadowMapPixelShader",T=`#include<shadowMapFragmentExtraDeclaration>
#ifdef ALPHATEXTURE
varying vec2 vUV;uniform sampler2D diffuseSampler;
#endif
#ifdef ALPHATESTFACTOR
uniform float alphaTestFactor;
#endif
#include<clipPlaneFragmentDeclaration>
#define CUSTOM_FRAGMENT_DEFINITIONS
void main(void)
{
#include<clipPlaneFragment>
#ifdef ALPHATEXTURE
vec4 opacityMap=texture2D(diffuseSampler,vUV);
#ifdef ALPHAFROMRED
float alphaFromAlphaTexture=opacityMap.r;
#else
float alphaFromAlphaTexture=opacityMap.a;
#endif
#if SM_SOFTTRANSPARENTSHADOW==1
if (softTransparentShadowSM.y==1.0) {opacityMap.rgb=opacityMap.rgb*vec3(0.3,0.59,0.11);alphaFromAlphaTexture=opacityMap.x+opacityMap.y+opacityMap.z;}
#endif
#ifdef ALPHATESTVALUE
#ifdef ALPHATESTFACTOR
if (alphaFromAlphaTexture*alphaTestFactor<ALPHATESTVALUE)
discard;
#else
if (alphaFromAlphaTexture<ALPHATESTVALUE)
discard;
#endif
#endif
#endif
#if SM_SOFTTRANSPARENTSHADOW==1
#ifdef ALPHATEXTURE
if ((bayerDither8(floor(mod(gl_FragCoord.xy,8.0))))/64.0>=softTransparentShadowSM.x*alphaFromAlphaTexture) discard;
#else
if ((bayerDither8(floor(mod(gl_FragCoord.xy,8.0))))/64.0>=softTransparentShadowSM.x) discard;
#endif
#endif
#include<shadowMapFragment>
}`;a.ShadersStore[i]||(a.ShadersStore[i]=T);u=[f,c,m,n,d,l];for(let e of u)a.IncludesShadersStore[e.name]||(a.IncludesShadersStore[e.name]=e.shader);_={name:i,shader:T}});export{_ as a,E as b};
