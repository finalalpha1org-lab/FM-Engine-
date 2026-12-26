import{a,b as s}from"./chunk-OYDU2YFL.js";import{a as o,b as S}from"./chunk-7KGGRLVW.js";import{a as t,b as c}from"./chunk-M7XF6FPQ.js";import{a as i,b as m}from"./chunk-MWW4NE5K.js";import{a as e,b as l}from"./chunk-4GOEMLPW.js";import{b as d}from"./chunk-OGCPYIWW.js";var r,f,u,F,g=d(()=>{l();S();c();m();s();r="colorPixelShader",f=`#if defined(VERTEXCOLOR) || defined(INSTANCESCOLOR) && defined(INSTANCES)
#define VERTEXCOLOR
varying vColor: vec4f;
#else
uniform color: vec4f;
#endif
#include<clipPlaneFragmentDeclaration>
#include<fogFragmentDeclaration>
#define CUSTOM_FRAGMENT_DEFINITIONS
@fragment
fn main(input: FragmentInputs)->FragmentOutputs {
#define CUSTOM_FRAGMENT_MAIN_BEGIN
#include<clipPlaneFragment>
#if defined(VERTEXCOLOR) || defined(INSTANCESCOLOR) && defined(INSTANCES)
fragmentOutputs.color=input.vColor;
#else
fragmentOutputs.color=uniforms.color;
#endif
#include<fogFragment>(color,fragmentOutputs.color)
#define CUSTOM_FRAGMENT_MAIN_END
}`;e.ShadersStoreWGSL[r]||(e.ShadersStoreWGSL[r]=f);u=[o,t,i,a];for(let n of u)e.IncludesShadersStoreWGSL[n.name]||(e.IncludesShadersStoreWGSL[n.name]=n.shader);F={name:r,shader:f}});export{F as a,g as b};
