import{a as i,b as p}from"./chunk-WILWGC6A.js";import{a,b as f}from"./chunk-PCF5QX6Z.js";import{a as t,b as S}from"./chunk-7KGGRLVW.js";import{a as o,b as d}from"./chunk-MWW4NE5K.js";import{a as e,b as c}from"./chunk-4GOEMLPW.js";import{b as m}from"./chunk-OGCPYIWW.js";var r,l,s,I,u=m(()=>{c();S();f();p();d();r="linePixelShader",l=`#include<clipPlaneFragmentDeclaration>
uniform color: vec4f;
#include<logDepthDeclaration>
#define CUSTOM_FRAGMENT_DEFINITIONS
@fragment
fn main(input: FragmentInputs)->FragmentOutputs {
#define CUSTOM_FRAGMENT_MAIN_BEGIN
#include<logDepthFragment>
#include<clipPlaneFragment>
fragmentOutputs.color=uniforms.color;
#define CUSTOM_FRAGMENT_MAIN_END
}`;e.ShadersStoreWGSL[r]||(e.ShadersStoreWGSL[r]=l);s=[t,a,i,o];for(let n of s)e.IncludesShadersStoreWGSL[n.name]||(e.IncludesShadersStoreWGSL[n.name]=n.shader);I={name:r,shader:l}});export{I as a,u as b};
