import{a as s,b as N}from"./chunk-PLNPA245.js";import{a as p,b as g}from"./chunk-T4Z2AYQS.js";import{a as d,b as T}from"./chunk-AULPQNDK.js";import{a as c,b}from"./chunk-AAKKLLCY.js";import{a as n,b as u}from"./chunk-CDXR6QAE.js";import{a as i,b as V}from"./chunk-MJCWJMEA.js";import{a as t,b as h,c as l,d as W}from"./chunk-B5RTCIOZ.js";import{a as m,b as M}from"./chunk-FSWQ5V6Q.js";import{a,b as f}from"./chunk-ALMVF535.js";import{a as e,b as x}from"./chunk-4GOEMLPW.js";import{b as v}from"./chunk-OGCPYIWW.js";var o,S,D,E,C=v(()=>{x();f();h();T();b();u();N();g();V();M();W();o="meshUVSpaceRendererVertexShader",S=`precision highp float;attribute vec3 position;attribute vec3 normal;attribute vec2 uv;uniform mat4 projMatrix;varying vec2 vDecalTC;
#include<bonesDeclaration>
#include<bakedVertexAnimationDeclaration>
#include<morphTargetsVertexGlobalDeclaration>
#include<morphTargetsVertexDeclaration>[0..maxSimultaneousMorphTargets]
#include<instancesDeclaration>
void main(void) {vec3 positionUpdated=position;vec3 normalUpdated=normal;
#include<morphTargetsVertexGlobal>
#include<morphTargetsVertex>[0..maxSimultaneousMorphTargets]
#include<instancesVertex>
#include<bonesVertex>
#include<bakedVertexAnimation>
vec4 worldPos=finalWorld*vec4(positionUpdated,1.0);mat3 normWorldSM=mat3(finalWorld);vec3 vNormalW;
#if defined(INSTANCES) && defined(THIN_INSTANCES)
vNormalW=normalUpdated/vec3(dot(normWorldSM[0],normWorldSM[0]),dot(normWorldSM[1],normWorldSM[1]),dot(normWorldSM[2],normWorldSM[2]));vNormalW=normalize(normWorldSM*vNormalW);
#else
#ifdef NONUNIFORMSCALING
normWorldSM=transposeMat3(inverseMat3(normWorldSM));
#endif
vNormalW=normalize(normWorldSM*normalUpdated);
#endif
vec3 normalView=normalize((projMatrix*vec4(vNormalW,0.0)).xyz);vec3 decalTC=(projMatrix*worldPos).xyz;vDecalTC=decalTC.xy;gl_Position=vec4(uv*2.0-1.0,normalView.z>0.0 ? 2. : decalTC.z,1.0);}`;e.ShadersStore[o]||(e.ShadersStore[o]=S);D=[a,t,d,c,n,s,p,i,m,l];for(let r of D)e.IncludesShadersStore[r.name]||(e.IncludesShadersStore[r.name]=r.shader);E={name:o,shader:S}});export{E as a,C as b};
