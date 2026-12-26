import{a as v,b as O}from"./chunk-JYXPJJNB.js";import{a as l,b as P}from"./chunk-2AX2DGHY.js";import{a as c,b as I}from"./chunk-CYLZHZOF.js";import{a as u,b as A}from"./chunk-PCF5QX6Z.js";import{a as p,b as M}from"./chunk-DSJCCRWV.js";import{a as x,b as E}from"./chunk-2VC7QL67.js";import{a,b as D}from"./chunk-E325TV2H.js";import{a as i,b as L}from"./chunk-532IVFP7.js";import{a as f,b as U}from"./chunk-7R7CQIIH.js";import{a as s,b}from"./chunk-7M4MHF4D.js";import{a as m,b as g}from"./chunk-EQUPBJ4R.js";import{a as o,b as G}from"./chunk-E6KP5XL2.js";import{a as n,b as W}from"./chunk-EELNNURZ.js";import{a as d,b as T}from"./chunk-QXSNSMFO.js";import{a as e,b as h}from"./chunk-4GOEMLPW.js";import{b as V}from"./chunk-OGCPYIWW.js";var r,S,k,Y,w=V(()=>{h();G();L();P();I();W();D();A();M();E();U();T();b();g();O();r="outlineVertexShader",S=`attribute position: vec3f;attribute normal: vec3f;
#include<bonesDeclaration>
#include<bakedVertexAnimationDeclaration>
#include<morphTargetsVertexGlobalDeclaration>
#include<morphTargetsVertexDeclaration>[0..maxSimultaneousMorphTargets]
#include<clipPlaneVertexDeclaration>
uniform offset: f32;
#include<instancesDeclaration>
uniform viewProjection: mat4x4f;
#ifdef ALPHATEST
varying vUV: vec2f;uniform diffuseMatrix: mat4x4f; 
#ifdef UV1
attribute uv: vec2f;
#endif
#ifdef UV2
attribute uv2: vec2f;
#endif
#endif
#include<logDepthDeclaration>
#define CUSTOM_VERTEX_DEFINITIONS
@vertex
fn main(input: VertexInputs)->FragmentInputs {var positionUpdated: vec3f=vertexInputs.position;var normalUpdated: vec3f=vertexInputs.normal;
#ifdef UV1
var uvUpdated: vec2f=vertexInputs.uv;
#endif
#ifdef UV2
var uv2Updated: vec2f=vertexInputs.uv2;
#endif
#include<morphTargetsVertexGlobal>
#include<morphTargetsVertex>[0..maxSimultaneousMorphTargets]
var offsetPosition: vec3f=positionUpdated+(normalUpdated*uniforms.offset);
#include<instancesVertex>
#include<bonesVertex>
#include<bakedVertexAnimation>
var worldPos: vec4f=finalWorld*vec4f(offsetPosition,1.0);vertexOutputs.position=uniforms.viewProjection*worldPos;
#ifdef ALPHATEST
#ifdef UV1
vertexOutputs.vUV=(uniforms.diffuseMatrix*vec4f(uvUpdated,1.0,0.0)).xy;
#endif
#ifdef UV2
vertexOutputs.vUV=(uniforms.diffuseMatrix*vec4f(uv2Updated,1.0,0.0)).xy;
#endif
#endif
#include<clipPlaneVertex>
#include<logDepthVertex>
}
`;e.ShadersStoreWGSL[r]||(e.ShadersStoreWGSL[r]=S);k=[o,i,l,c,n,a,u,p,x,f,d,s,m,v];for(let t of k)e.IncludesShadersStoreWGSL[t.name]||(e.IncludesShadersStoreWGSL[t.name]=t.shader);Y={name:r,shader:S}});export{Y as a,w as b};
