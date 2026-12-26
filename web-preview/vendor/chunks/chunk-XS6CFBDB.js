import{a as c,b as L}from"./chunk-2AX2DGHY.js";import{a as d,b}from"./chunk-CYLZHZOF.js";import{a as l,b as g}from"./chunk-DSJCCRWV.js";import{a as p,b as D}from"./chunk-2VC7QL67.js";import{a as n,b as G}from"./chunk-E325TV2H.js";import{a as i,b as h}from"./chunk-532IVFP7.js";import{a,b as V}from"./chunk-7R7CQIIH.js";import{a as m,b as W}from"./chunk-7M4MHF4D.js";import{a as o,b as x}from"./chunk-E6KP5XL2.js";import{a as s,b as v}from"./chunk-QXSNSMFO.js";import{a as e,b as u}from"./chunk-4GOEMLPW.js";import{b as S}from"./chunk-OGCPYIWW.js";var t,f,I,y,T=S(()=>{u();x();h();L();b();G();g();D();V();v();W();t="pickingVertexShader",f=`attribute position: vec3f;
#if defined(INSTANCES)
attribute instanceMeshID: f32;
#endif
#include<bonesDeclaration>
#include<bakedVertexAnimationDeclaration>
#include<morphTargetsVertexGlobalDeclaration>
#include<morphTargetsVertexDeclaration>[0..maxSimultaneousMorphTargets]
#include<instancesDeclaration>
uniform viewProjection: mat4x4f;
#if defined(INSTANCES)
flat varying vMeshID: f32;
#endif
@vertex
fn main(input : VertexInputs)->FragmentInputs {var positionUpdated: vec3f=vertexInputs.position;
#include<morphTargetsVertexGlobal>
#include<morphTargetsVertex>[0..maxSimultaneousMorphTargets]
#include<instancesVertex>
#include<bonesVertex>
#include<bakedVertexAnimation>
var worldPos: vec4f=finalWorld*vec4f(positionUpdated,1.0);vertexOutputs.position=uniforms.viewProjection*worldPos;
#if defined(INSTANCES)
vertexOutputs.vMeshID=vertexInputs.instanceMeshID;
#endif
}
`;e.ShadersStoreWGSL[t]||(e.ShadersStoreWGSL[t]=f);I=[o,i,c,d,n,l,p,a,s,m];for(let r of I)e.IncludesShadersStoreWGSL[r.name]||(e.IncludesShadersStoreWGSL[r.name]=r.shader);y={name:t,shader:f}});export{y as a,T as b};
