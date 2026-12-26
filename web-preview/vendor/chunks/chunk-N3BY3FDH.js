import{a as S,b as T}from"./chunk-HPL4NAPM.js";import{a as c,b as E}from"./chunk-E325TV2H.js";import{a as t,b as L}from"./chunk-532IVFP7.js";import{a as f,b as W}from"./chunk-7R7CQIIH.js";import{a as l,b as O}from"./chunk-7M4MHF4D.js";import{a as s,b as D}from"./chunk-NCQCRONE.js";import{a,b as G}from"./chunk-HAZFWMOO.js";import{a as m,b as C}from"./chunk-EQUPBJ4R.js";import{a as i,b as V}from"./chunk-E6KP5XL2.js";import{a as n,b as v}from"./chunk-EELNNURZ.js";import{a as d,b as I}from"./chunk-QXSNSMFO.js";import{a as e,b as u}from"./chunk-4GOEMLPW.js";import{b as p}from"./chunk-OGCPYIWW.js";var o,x,b,j,N=p(()=>{u();V();L();v();G();E();W();I();O();C();D();T();o="colorVertexShader",x=`attribute position: vec3f;
#ifdef VERTEXCOLOR
attribute color: vec4f;
#endif
#include<bonesDeclaration>
#include<bakedVertexAnimationDeclaration>
#include<clipPlaneVertexDeclaration>
#include<fogVertexDeclaration>
#ifdef FOG
uniform view: mat4x4f;
#endif
#include<instancesDeclaration>
uniform viewProjection: mat4x4f;
#if defined(VERTEXCOLOR) || defined(INSTANCESCOLOR) && defined(INSTANCES)
varying vColor: vec4f;
#endif
#define CUSTOM_VERTEX_DEFINITIONS
@vertex
fn main(input : VertexInputs)->FragmentInputs {
#define CUSTOM_VERTEX_MAIN_BEGIN
#ifdef VERTEXCOLOR
var colorUpdated: vec4f=vertexInputs.color;
#endif
#include<instancesVertex>
#include<bonesVertex>
#include<bakedVertexAnimation>
var worldPos: vec4f=finalWorld* vec4f(vertexInputs.position,1.0);vertexOutputs.position=uniforms.viewProjection*worldPos;
#include<clipPlaneVertex>
#include<fogVertex>
#include<vertexColorMixing>
#define CUSTOM_VERTEX_MAIN_END
}`;e.ShadersStoreWGSL[o]||(e.ShadersStoreWGSL[o]=x);b=[i,t,n,a,c,f,d,l,m,s,S];for(let r of b)e.IncludesShadersStoreWGSL[r.name]||(e.IncludesShadersStoreWGSL[r.name]=r.shader);j={name:o,shader:x}});export{j as a,N as b};
