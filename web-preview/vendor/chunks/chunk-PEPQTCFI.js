import{a as t,b as s}from"./chunk-5N2CJEAI.js";import{a,b as S}from"./chunk-EOGVWEWP.js";import{a as n,b as c}from"./chunk-GBGSWOFO.js";import{a as o,b as m}from"./chunk-W2HWRFCM.js";import{a as e,b as f}from"./chunk-4GOEMLPW.js";import{b as d}from"./chunk-OGCPYIWW.js";var i,l,p,F,g=d(()=>{f();c();S();m();s();i="outlinePixelShader",l=`#ifdef LOGARITHMICDEPTH
#extension GL_EXT_frag_depth : enable
#endif
uniform vec4 color;
#ifdef ALPHATEST
varying vec2 vUV;uniform sampler2D diffuseSampler;
#endif
#include<clipPlaneFragmentDeclaration>
#include<logDepthDeclaration>
#define CUSTOM_FRAGMENT_DEFINITIONS
void main(void) {
#define CUSTOM_FRAGMENT_MAIN_BEGIN
#include<clipPlaneFragment>
#ifdef ALPHATEST
if (texture2D(diffuseSampler,vUV).a<0.4)
discard;
#endif
#include<logDepthFragment>
gl_FragColor=color;
#define CUSTOM_FRAGMENT_MAIN_END
}`;e.ShadersStore[i]||(e.ShadersStore[i]=l);p=[n,a,o,t];for(let r of p)e.IncludesShadersStore[r.name]||(e.IncludesShadersStore[r.name]=r.shader);F={name:i,shader:l}});export{F as a,g as b};
