import{a as v,b as _}from"./chunk-PLI4XIJQ.js";import{a as u,b as w}from"./chunk-PLNPA245.js";import{a as V,b as G}from"./chunk-T4Z2AYQS.js";import{a as m,b as E}from"./chunk-AULPQNDK.js";import{a as s,b as I}from"./chunk-AAKKLLCY.js";import{a as p,b as k}from"./chunk-EOGVWEWP.js";import{a as n,b}from"./chunk-CDXR6QAE.js";import{a as d,b as g}from"./chunk-MJCWJMEA.js";import{a as i,b as U,c,d as A}from"./chunk-B5RTCIOZ.js";import{a as l,b as P}from"./chunk-FSWQ5V6Q.js";import{a as f,b as M}from"./chunk-FWNYLDGV.js";import{a as r,b as S}from"./chunk-ALMVF535.js";import{a,b as T}from"./chunk-CSECOJ36.js";import{a as e,b as D}from"./chunk-4GOEMLPW.js";import{b as h}from"./chunk-OGCPYIWW.js";var o,x,j,Y,H=h(()=>{D();S();U();E();I();T();b();k();w();G();g();P();A();M();_();o="outlineVertexShader",x=`attribute vec3 position;attribute vec3 normal;
#include<bonesDeclaration>
#include<bakedVertexAnimationDeclaration>
#include<morphTargetsVertexGlobalDeclaration>
#include<morphTargetsVertexDeclaration>[0..maxSimultaneousMorphTargets]
#include<clipPlaneVertexDeclaration>
uniform float offset;
#include<instancesDeclaration>
uniform mat4 viewProjection;
#ifdef ALPHATEST
varying vec2 vUV;uniform mat4 diffuseMatrix;
#ifdef UV1
attribute vec2 uv;
#endif
#ifdef UV2
attribute vec2 uv2;
#endif
#endif
#include<logDepthDeclaration>
#define CUSTOM_VERTEX_DEFINITIONS
void main(void)
{vec3 positionUpdated=position;vec3 normalUpdated=normal;
#ifdef UV1
vec2 uvUpdated=uv;
#endif
#ifdef UV2
vec2 uv2Updated=uv2;
#endif
#include<morphTargetsVertexGlobal>
#include<morphTargetsVertex>[0..maxSimultaneousMorphTargets]
vec3 offsetPosition=positionUpdated+(normalUpdated*offset);
#include<instancesVertex>
#include<bonesVertex>
#include<bakedVertexAnimation>
vec4 worldPos=finalWorld*vec4(offsetPosition,1.0);gl_Position=viewProjection*worldPos;
#ifdef ALPHATEST
#ifdef UV1
vUV=vec2(diffuseMatrix*vec4(uvUpdated,1.0,0.0));
#endif
#ifdef UV2
vUV=vec2(diffuseMatrix*vec4(uv2Updated,1.0,0.0));
#endif
#endif
#include<clipPlaneVertex>
#include<logDepthVertex>
}
`;e.ShadersStore[o]||(e.ShadersStore[o]=x);j=[r,i,m,s,a,n,p,u,V,d,l,c,f,v];for(let t of j)e.IncludesShadersStore[t.name]||(e.IncludesShadersStore[t.name]=t.shader);Y={name:o,shader:x}});export{Y as a,H as b};
