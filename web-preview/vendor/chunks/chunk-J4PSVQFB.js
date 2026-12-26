import{a as m,b as D}from"./chunk-PLNPA245.js";import{a as l,b as E}from"./chunk-T4Z2AYQS.js";import{a as c,b as g}from"./chunk-AULPQNDK.js";import{a as s,b}from"./chunk-AAKKLLCY.js";import{a as n,b as S}from"./chunk-CDXR6QAE.js";import{a,b as h}from"./chunk-MJCWJMEA.js";import{a as o,b as x,c as f,d as U}from"./chunk-B5RTCIOZ.js";import{a as d,b as T}from"./chunk-FSWQ5V6Q.js";import{a as r,b as v}from"./chunk-ALMVF535.js";import{a as e,b as V}from"./chunk-4GOEMLPW.js";import{b as p}from"./chunk-OGCPYIWW.js";var t,u,A,C,P=p(()=>{V();v();x();g();b();S();D();E();h();T();U();t="volumetricLightScatteringPassVertexShader",u=`attribute vec3 position;
#include<bonesDeclaration>
#include<bakedVertexAnimationDeclaration>
#include<morphTargetsVertexGlobalDeclaration>
#include<morphTargetsVertexDeclaration>[0..maxSimultaneousMorphTargets]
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
#define CUSTOM_VERTEX_DEFINITIONS
void main(void)
{vec3 positionUpdated=position;
#if (defined(ALPHATEST) || defined(NEED_UV)) && defined(UV1)
vec2 uvUpdated=uv;
#endif
#if (defined(ALPHATEST) || defined(NEED_UV)) && defined(UV2)
vec2 uv2Updated=uv2;
#endif
#include<morphTargetsVertexGlobal>
#include<morphTargetsVertex>[0..maxSimultaneousMorphTargets]
#include<instancesVertex>
#include<bonesVertex>
#include<bakedVertexAnimation>
gl_Position=viewProjection*finalWorld*vec4(positionUpdated,1.0);
#if defined(ALPHATEST) || defined(BASIC_RENDER)
#ifdef UV1
vUV=vec2(diffuseMatrix*vec4(uvUpdated,1.0,0.0));
#endif
#ifdef UV2
vUV=vec2(diffuseMatrix*vec4(uv2Updated,1.0,0.0));
#endif
#endif
}
`;e.ShadersStore[t]||(e.ShadersStore[t]=u);A=[r,o,c,s,n,m,l,a,d,f];for(let i of A)e.IncludesShadersStore[i.name]||(e.IncludesShadersStore[i.name]=i.shader);C={name:t,shader:u}});export{C as a,P as b};
