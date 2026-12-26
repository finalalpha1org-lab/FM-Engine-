import{a as s,b as U}from"./chunk-2AX2DGHY.js";import{a as m,b as G}from"./chunk-CYLZHZOF.js";import{a as u,b as g}from"./chunk-DSJCCRWV.js";import{a as c,b as W}from"./chunk-2VC7QL67.js";import{a as o,b as V}from"./chunk-E325TV2H.js";import{a as n,b as x}from"./chunk-532IVFP7.js";import{a,b as h}from"./chunk-7R7CQIIH.js";import{a as f,b as T}from"./chunk-7M4MHF4D.js";import{a as i,b as S}from"./chunk-E6KP5XL2.js";import{a as d,b as L}from"./chunk-QXSNSMFO.js";import{a as e,b as v}from"./chunk-4GOEMLPW.js";import{b as l}from"./chunk-OGCPYIWW.js";var r,p,b,j,D=l(()=>{v();S();x();U();G();V();g();W();h();L();T();r="volumetricLightScatteringPassVertexShader",p=`attribute position: vec3f;
#include<bonesDeclaration>
#include<bakedVertexAnimationDeclaration>
#include<morphTargetsVertexGlobalDeclaration>
#include<morphTargetsVertexDeclaration>[0..maxSimultaneousMorphTargets]
#include<instancesDeclaration>
uniform viewProjection: mat4x4f;uniform depthValues: vec2f;
#if defined(ALPHATEST) || defined(NEED_UV)
varying vUV: vec2f;uniform diffuseMatrix: mat4x4f;
#ifdef UV1
attribute uv: vec2f;
#endif
#ifdef UV2
attribute uv2: vec2f;
#endif
#endif
#define CUSTOM_VERTEX_DEFINITIONS
@vertex
fn main(input: VertexInputs)->FragmentInputs {var positionUpdated: vec3f=vertexInputs.position;
#if (defined(ALPHATEST) || defined(NEED_UV)) && defined(UV1)
var uvUpdated: vec2f=vertexInputs.uv;
#endif
#if (defined(ALPHATEST) || defined(NEED_UV)) && defined(UV2)
var uv2Updated: vec2f=vertexInputs.uv2;
#endif
#include<morphTargetsVertexGlobal>
#include<morphTargetsVertex>[0..maxSimultaneousMorphTargets]
#include<instancesVertex>
#include<bonesVertex>
#include<bakedVertexAnimation>
vertexOutputs.position=uniforms.viewProjection*finalWorld*vec4f(positionUpdated,1.0);
#if defined(ALPHATEST) || defined(NEED_UV)
#ifdef UV1
vertexOutputs.vUV=(uniforms.diffuseMatrix*vec4f(uvUpdated,1.0,0.0)).xy;
#endif
#ifdef UV2
vertexOutputs.vUV=(uniforms.diffuseMatrix*vec4f(uv2Updated,1.0,0.0)).xy;
#endif
#endif
}
`;e.ShadersStoreWGSL[r]||(e.ShadersStoreWGSL[r]=p);b=[i,n,s,m,o,u,c,a,d,f];for(let t of b)e.IncludesShadersStoreWGSL[t.name]||(e.IncludesShadersStoreWGSL[t.name]=t.shader);j={name:r,shader:p}});export{j as a,D as b};
