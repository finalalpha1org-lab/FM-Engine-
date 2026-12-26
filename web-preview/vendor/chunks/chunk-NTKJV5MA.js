import{a as d,b as M}from"./chunk-2AX2DGHY.js";import{a as s,b as T}from"./chunk-CYLZHZOF.js";import{a as c,b as L}from"./chunk-DSJCCRWV.js";import{a as f,b}from"./chunk-2VC7QL67.js";import{a as n,b as u}from"./chunk-E325TV2H.js";import{a,b as W}from"./chunk-532IVFP7.js";import{a as i,b as V}from"./chunk-7R7CQIIH.js";import{a as l,b as G}from"./chunk-7M4MHF4D.js";import{a as t,b as v}from"./chunk-E6KP5XL2.js";import{a as m,b as h}from"./chunk-QXSNSMFO.js";import{a as e,b as x}from"./chunk-4GOEMLPW.js";import{b as p}from"./chunk-OGCPYIWW.js";var o,S,N,R,g=p(()=>{x();v();W();M();T();u();L();b();V();h();G();o="meshUVSpaceRendererVertexShader",S=`attribute position: vec3f;attribute normal: vec3f;attribute uv: vec2f;uniform projMatrix: mat4x4f;varying vDecalTC: vec2f;
#include<bonesDeclaration>
#include<bakedVertexAnimationDeclaration>
#include<morphTargetsVertexGlobalDeclaration>
#include<morphTargetsVertexDeclaration>[0..maxSimultaneousMorphTargets]
#include<instancesDeclaration>
@vertex
fn main(input : VertexInputs)->FragmentInputs {var positionUpdated: vec3f=vertexInputs.position;var normalUpdated: vec3f=vertexInputs.normal;
#include<morphTargetsVertexGlobal>
#include<morphTargetsVertex>[0..maxSimultaneousMorphTargets]
#include<instancesVertex>
#include<bonesVertex>
#include<bakedVertexAnimation>
var worldPos: vec4f=finalWorld* vec4f(positionUpdated,1.0);var normWorldSM: mat3x3f= mat3x3f(finalWorld[0].xyz,finalWorld[1].xyz,finalWorld[2].xyz);var vNormalW: vec3f;
#if defined(INSTANCES) && defined(THIN_INSTANCES)
vNormalW=normalUpdated/ vec3f(dot(normWorldSM[0],normWorldSM[0]),dot(normWorldSM[1],normWorldSM[1]),dot(normWorldSM[2],normWorldSM[2]));vNormalW=normalize(normWorldSM*vNormalW);
#else
#ifdef NONUNIFORMSCALING
normWorldSM=transposeMat3(inverseMat3(normWorldSM));
#endif
vNormalW=normalize(normWorldSM*normalUpdated);
#endif
var normalView: vec3f=normalize((uniforms.projMatrix* vec4f(vNormalW,0.0)).xyz);var decalTC: vec3f=(uniforms.projMatrix*worldPos).xyz;vertexOutputs.vDecalTC=decalTC.xy;vertexOutputs.position=vec4f(vertexInputs.uv*2.0-1.0,select(decalTC.z,2.,normalView.z>0.0),1.0);}`;e.ShadersStoreWGSL[o]||(e.ShadersStoreWGSL[o]=S);N=[t,a,d,s,n,c,f,i,m,l];for(let r of N)e.IncludesShadersStoreWGSL[r.name]||(e.IncludesShadersStoreWGSL[r.name]=r.shader);R={name:o,shader:S}});export{R as a,g as b};
