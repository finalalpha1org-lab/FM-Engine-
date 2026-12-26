import{a as l,b as I}from"./chunk-PLNPA245.js";import{a as p,b as A}from"./chunk-T4Z2AYQS.js";import{a as m,b as T}from"./chunk-AULPQNDK.js";import{a as c,b as v}from"./chunk-AAKKLLCY.js";import{a as n,b as V}from"./chunk-CDXR6QAE.js";import{a,b}from"./chunk-MJCWJMEA.js";import{a as i,b as S,c as d,d as D}from"./chunk-B5RTCIOZ.js";import{a as s,b as g}from"./chunk-FSWQ5V6Q.js";import{a as t,b as u}from"./chunk-ALMVF535.js";import{a as e,b as x}from"./chunk-4GOEMLPW.js";import{b as h}from"./chunk-OGCPYIWW.js";var o,f,k,q,M=h(()=>{x();u();S();T();v();V();I();A();b();g();D();o="pickingVertexShader",f=`attribute vec3 position;
#if defined(INSTANCES)
attribute float instanceMeshID;
#endif
#include<bonesDeclaration>
#include<bakedVertexAnimationDeclaration>
#include<morphTargetsVertexGlobalDeclaration>
#include<morphTargetsVertexDeclaration>[0..maxSimultaneousMorphTargets]
#include<instancesDeclaration>
uniform mat4 viewProjection;
#if defined(INSTANCES)
flat varying float vMeshID;
#endif
void main(void) {vec3 positionUpdated=position;
#include<morphTargetsVertexGlobal>
#include<morphTargetsVertex>[0..maxSimultaneousMorphTargets]
#include<instancesVertex>
#include<bonesVertex>
#include<bakedVertexAnimation>
vec4 worldPos=finalWorld*vec4(positionUpdated,1.0);gl_Position=viewProjection*worldPos;
#if defined(INSTANCES)
vMeshID=instanceMeshID;
#endif
}
`;e.ShadersStore[o]||(e.ShadersStore[o]=f);k=[t,i,m,c,n,l,p,a,s,d];for(let r of k)e.IncludesShadersStore[r.name]||(e.IncludesShadersStore[r.name]=r.shader);q={name:o,shader:f}});export{q as a,M as b};
