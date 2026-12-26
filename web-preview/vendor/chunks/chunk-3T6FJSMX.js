import{a as c,b as P}from"./chunk-PLNPA245.js";import{a as p,b as G}from"./chunk-T4Z2AYQS.js";import{a as m,b as D}from"./chunk-AULPQNDK.js";import{a as d,b as T}from"./chunk-AAKKLLCY.js";import{a,b as S}from"./chunk-CDXR6QAE.js";import{a as n,b}from"./chunk-MJCWJMEA.js";import{a as t,b as h,c as s,d as v}from"./chunk-B5RTCIOZ.js";import{a as l,b as g}from"./chunk-FSWQ5V6Q.js";import{a as i,b as V}from"./chunk-ALMVF535.js";import{a as e,b as u}from"./chunk-4GOEMLPW.js";import{b as f}from"./chunk-OGCPYIWW.js";var r,x,_,F,z=f(()=>{u();V();h();S();D();T();P();G();b();g();v();r="iblVoxelGridVertexShader",x=`attribute vec3 position;varying vec3 vNormalizedPosition;
#include<bonesDeclaration>
#include<bakedVertexAnimationDeclaration>
#include<instancesDeclaration>
#include<morphTargetsVertexGlobalDeclaration>
#include<morphTargetsVertexDeclaration>[0..maxSimultaneousMorphTargets]
uniform mat4 invWorldScale;uniform mat4 viewMatrix;void main(void) {vec3 positionUpdated=position;
#include<morphTargetsVertexGlobal>
#include<morphTargetsVertex>[0..maxSimultaneousMorphTargets]
#include<instancesVertex>
#include<bonesVertex>
#include<bakedVertexAnimation>
vec4 worldPos=finalWorld*vec4(positionUpdated,1.0);gl_Position=viewMatrix*invWorldScale*worldPos;vNormalizedPosition.xyz=gl_Position.xyz*0.5+0.5;
#ifdef IS_NDC_HALF_ZRANGE
gl_Position.z=gl_Position.z*0.5+0.5;
#endif
}`;e.ShadersStore[r]||(e.ShadersStore[r]=x);_=[i,t,a,m,d,c,p,n,l,s];for(let o of _)e.IncludesShadersStore[o.name]||(e.IncludesShadersStore[o.name]=o.shader);F={name:r,shader:x}});export{F as a,z as b};
