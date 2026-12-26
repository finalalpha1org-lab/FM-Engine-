import{a as l,b as p}from"./chunk-5N2CJEAI.js";import{a,b as S}from"./chunk-EOGVWEWP.js";import{a as o,b as m}from"./chunk-GBGSWOFO.js";import{a as i,b as f}from"./chunk-W2HWRFCM.js";import{a as e,b as d}from"./chunk-4GOEMLPW.js";import{b as c}from"./chunk-OGCPYIWW.js";var n,t,s,T,h=c(()=>{d();m();S();p();f();n="linePixelShader",t=`#include<clipPlaneFragmentDeclaration>
uniform vec4 color;
#ifdef LOGARITHMICDEPTH
#extension GL_EXT_frag_depth : enable
#endif
#include<logDepthDeclaration>
#define CUSTOM_FRAGMENT_DEFINITIONS
void main(void) {
#define CUSTOM_FRAGMENT_MAIN_BEGIN
#include<logDepthFragment>
#include<clipPlaneFragment>
gl_FragColor=color;
#define CUSTOM_FRAGMENT_MAIN_END
}`;e.ShadersStore[n]||(e.ShadersStore[n]=t);s=[o,a,l,i];for(let r of s)e.IncludesShadersStore[r.name]||(e.IncludesShadersStore[r.name]=r.shader);T={name:n,shader:t}});export{T as a,h as b};
