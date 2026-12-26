import{a as d,b as g}from"./chunk-BS3RCCFA.js";import{a as n,b as t}from"./chunk-GBGSWOFO.js";import{a as i,b as S}from"./chunk-7BJ567L3.js";import{a,b as m}from"./chunk-W2HWRFCM.js";import{a as e,b as f}from"./chunk-4GOEMLPW.js";import{b as c}from"./chunk-OGCPYIWW.js";var r,l,C,I,N=c(()=>{f();t();S();m();g();r="colorPixelShader",l=`#if defined(VERTEXCOLOR) || defined(INSTANCESCOLOR) && defined(INSTANCES)
#define VERTEXCOLOR
varying vec4 vColor;
#else
uniform vec4 color;
#endif
#include<clipPlaneFragmentDeclaration>
#include<fogFragmentDeclaration>
#define CUSTOM_FRAGMENT_DEFINITIONS
void main(void) {
#define CUSTOM_FRAGMENT_MAIN_BEGIN
#include<clipPlaneFragment>
#if defined(VERTEXCOLOR) || defined(INSTANCESCOLOR) && defined(INSTANCES)
gl_FragColor=vColor;
#else
gl_FragColor=color;
#endif
#include<fogFragment>(color,gl_FragColor)
#define CUSTOM_FRAGMENT_MAIN_END
}`;e.ShadersStore[r]||(e.ShadersStore[r]=l);C=[n,i,a,d];for(let o of C)e.IncludesShadersStore[o.name]||(e.IncludesShadersStore[o.name]=o.shader);I={name:r,shader:l}});export{I as a,N as b};
