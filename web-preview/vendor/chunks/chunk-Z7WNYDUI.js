import{a as h,b as N}from"./chunk-V2NVSRRB.js";import{a as v,b as w}from"./chunk-PLNPA245.js";import{a as x,b as y}from"./chunk-T4Z2AYQS.js";import{a as u,b as I}from"./chunk-AULPQNDK.js";import{a as V,b as R}from"./chunk-AAKKLLCY.js";import{a as f,b}from"./chunk-CDXR6QAE.js";import{a as c,b as A}from"./chunk-MJCWJMEA.js";import{a as d,b as U,c as m,d as C}from"./chunk-B5RTCIOZ.js";import{a as s,b as _}from"./chunk-FSWQ5V6Q.js";import{a as p,b as M}from"./chunk-FWNYLDGV.js";import{a,b as P}from"./chunk-ALMVF535.js";import{a as l,b as g}from"./chunk-CSECOJ36.js";import{a as e,b as n}from"./chunk-4GOEMLPW.js";import{b as o}from"./chunk-OGCPYIWW.js";var t,S,D,E=o(()=>{n();t="pointCloudVertexDeclaration",S=`#ifdef POINTSIZE
uniform float pointSize;
#endif
`;e.IncludesShadersStore[t]||(e.IncludesShadersStore[t]=S);D={name:t,shader:S}});var r,T,O,ie,k=o(()=>{n();P();U();I();R();g();b();E();w();y();A();_();C();M();N();r="depthVertexShader",T=`attribute vec3 position;
#include<bonesDeclaration>
#include<bakedVertexAnimationDeclaration>
#include<morphTargetsVertexGlobalDeclaration>
#include<morphTargetsVertexDeclaration>[0..maxSimultaneousMorphTargets]
#include<clipPlaneVertexDeclaration>
#include<instancesDeclaration>
uniform mat4 viewProjection;uniform vec2 depthValues;
#if defined(ALPHATEST) || defined(NEED_UV)
varying vec2 vUV;uniform mat4 diffuseMatrix;
#ifdef UV1
attribute vec2 uv;
#endif
#ifdef UV2
attribute vec2 uv2;
#endif
#endif
#ifdef STORE_CAMERASPACE_Z
uniform mat4 view;varying vec4 vViewPos;
#endif
#include<pointCloudVertexDeclaration>
varying float vDepthMetric;
#define CUSTOM_VERTEX_DEFINITIONS
void main(void)
{vec3 positionUpdated=position;
#ifdef UV1
vec2 uvUpdated=uv;
#endif
#ifdef UV2
vec2 uv2Updated=uv2;
#endif
#include<morphTargetsVertexGlobal>
#include<morphTargetsVertex>[0..maxSimultaneousMorphTargets]
#include<instancesVertex>
#include<bonesVertex>
#include<bakedVertexAnimation>
vec4 worldPos=finalWorld*vec4(positionUpdated,1.0);
#include<clipPlaneVertex>
gl_Position=viewProjection*worldPos;
#ifdef STORE_CAMERASPACE_Z
vViewPos=view*worldPos;
#else
#ifdef USE_REVERSE_DEPTHBUFFER
vDepthMetric=((-gl_Position.z+depthValues.x)/(depthValues.y));
#else
vDepthMetric=((gl_Position.z+depthValues.x)/(depthValues.y));
#endif
#endif
#if defined(ALPHATEST) || defined(BASIC_RENDER)
#ifdef UV1
vUV=vec2(diffuseMatrix*vec4(uvUpdated,1.0,0.0));
#endif
#ifdef UV2
vUV=vec2(diffuseMatrix*vec4(uv2Updated,1.0,0.0));
#endif
#endif
#include<pointCloudVertex>
}
`;e.ShadersStore[r]||(e.ShadersStore[r]=T);O=[a,d,u,V,l,f,D,v,x,c,s,m,p,h];for(let i of O)e.IncludesShadersStore[i.name]||(e.IncludesShadersStore[i.name]=i.shader);ie={name:r,shader:T}});export{ie as a,k as b};
