import{a as d,b as g}from"./chunk-PLNPA245.js";import{a as c,b as T}from"./chunk-T4Z2AYQS.js";import{a as m,b as S}from"./chunk-AULPQNDK.js";import{a as s,b}from"./chunk-AAKKLLCY.js";import{a,b as h,c as n,d as V}from"./chunk-B5RTCIOZ.js";import{a as i,b as f}from"./chunk-FSWQ5V6Q.js";import{a as t,b as x}from"./chunk-ALMVF535.js";import{a as e,b as u}from"./chunk-4GOEMLPW.js";import{b as p}from"./chunk-OGCPYIWW.js";var r,l,v,W,D=p(()=>{u();x();h();S();b();g();T();f();V();r="gpuTransformVertexShader",l=`attribute vec3 position;
#include<bonesDeclaration>
#include<bakedVertexAnimationDeclaration>
#include<morphTargetsVertexGlobalDeclaration>
#include<morphTargetsVertexDeclaration>[0..maxSimultaneousMorphTargets]
out vec3 outPosition;const mat4 identity=mat4(
vec4(1.0,0.0,0.0,0.0),
vec4(0.0,1.0,0.0,0.0),
vec4(0.0,0.0,1.0,0.0),
vec4(0.0,0.0,0.0,1.0)
);void main(void) {vec3 positionUpdated=position;
#include<morphTargetsVertexGlobal>
#include<morphTargetsVertex>[0..maxSimultaneousMorphTargets]
mat4 finalWorld=identity;
#include<bonesVertex>
#include<bakedVertexAnimation>
vec4 worldPos=finalWorld*vec4(positionUpdated,1.0);outPosition=worldPos.xyz;}`;e.ShadersStore[r]||(e.ShadersStore[r]=l);v=[t,a,m,s,d,c,i,n];for(let o of v)e.IncludesShadersStore[o.name]||(e.IncludesShadersStore[o.name]=o.shader);W={name:r,shader:l}});export{W as a,D as b};
