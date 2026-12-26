import{a as p,b}from"./chunk-PLNPA245.js";import{a as u,b as M}from"./chunk-T4Z2AYQS.js";import{a as s,b as D}from"./chunk-AULPQNDK.js";import{a as m,b as g}from"./chunk-AAKKLLCY.js";import{a,b as h}from"./chunk-CDXR6QAE.js";import{a as d,b as A}from"./chunk-MJCWJMEA.js";import{a as o,b as E,c as l,d as U}from"./chunk-B5RTCIOZ.js";import{a as f,b as P}from"./chunk-FSWQ5V6Q.js";import{a as c,b as _}from"./chunk-FWNYLDGV.js";import{a as r,b as x}from"./chunk-ALMVF535.js";import{a as n,b as T}from"./chunk-CSECOJ36.js";import{a as e,b as S}from"./chunk-4GOEMLPW.js";import{b as V}from"./chunk-OGCPYIWW.js";var t,v,I,B,C=V(()=>{S();x();E();D();g();T();h();b();M();A();P();U();_();t="selectionVertexShader",v=`attribute vec3 position;
#ifdef INSTANCES
attribute float instanceSelectionId;
#endif
#include<bonesDeclaration>
#include<bakedVertexAnimationDeclaration>
#include<morphTargetsVertexGlobalDeclaration>
#include<morphTargetsVertexDeclaration>[0..maxSimultaneousMorphTargets]
#include<clipPlaneVertexDeclaration>
#include<instancesDeclaration>
uniform mat4 viewProjection;
#ifdef STORE_CAMERASPACE_Z
uniform mat4 view;
#else
uniform vec2 depthValues;
#endif
#ifdef INSTANCES
flat varying float vSelectionId;
#endif
#ifdef STORE_CAMERASPACE_Z
varying float vViewPosZ;
#else
varying float vDepthMetric;
#endif
#ifdef ALPHATEST
varying vec2 vUV;uniform mat4 diffuseMatrix;
#ifdef UV1
attribute vec2 uv;
#endif
#ifdef UV2
attribute vec2 uv2;
#endif
#endif
#define CUSTOM_VERTEX_DEFINITIONS
void main(void) {
#define CUSTOM_VERTEX_MAIN_BEGIN
vec3 positionUpdated=position;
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
vec4 worldPos=finalWorld*vec4(positionUpdated,1.0);gl_Position=viewProjection*worldPos;
#ifdef ALPHATEST
#ifdef UV1
vUV=vec2(diffuseMatrix*vec4(uvUpdated,1.0,0.0));
#endif
#ifdef UV2
vUV=vec2(diffuseMatrix*vec4(uv2Updated,1.0,0.0));
#endif
#endif
#ifdef STORE_CAMERASPACE_Z
vViewPosZ=(view*worldPos).z;
#else
#ifdef USE_REVERSE_DEPTHBUFFER
vDepthMetric=((-gl_Position.z+depthValues.x)/(depthValues.y));
#else
vDepthMetric=((gl_Position.z+depthValues.x)/(depthValues.y));
#endif
#endif
#ifdef INSTANCES
vSelectionId=instanceSelectionId;
#endif
#include<clipPlaneVertex>
#define CUSTOM_VERTEX_MAIN_END
}
`;e.ShadersStore[t]||(e.ShadersStore[t]=v);I=[r,o,s,m,n,a,p,u,d,f,l,c];for(let i of I)e.IncludesShadersStore[i.name]||(e.IncludesShadersStore[i.name]=i.shader);B={name:t,shader:v}});C();export{B as selectionVertexShader};
