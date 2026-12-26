import{a as V,b as C}from"./chunk-VQ5JRUWH.js";import{a as d,b as I}from"./chunk-CDXR6QAE.js";import{a as c,b as O}from"./chunk-MJCWJMEA.js";import{a as n,b as E,c as f,d as D}from"./chunk-B5RTCIOZ.js";import{a as s,b as _}from"./chunk-PI7KODZ7.js";import{a,b as P}from"./chunk-HJGFBD5P.js";import{a as l,b as T}from"./chunk-FSWQ5V6Q.js";import{a as m,b as R}from"./chunk-FWNYLDGV.js";import{a as r,b as S}from"./chunk-ALMVF535.js";import{a as t,b as v}from"./chunk-CSECOJ36.js";import{a as e,b as u}from"./chunk-4GOEMLPW.js";import{b as p}from"./chunk-OGCPYIWW.js";var i,x,g,G,w=p(()=>{u();S();E();v();P();I();O();T();D();R();_();C();i="colorVertexShader",x=`attribute vec3 position;
#ifdef VERTEXCOLOR
attribute vec4 color;
#endif
#include<bonesDeclaration>
#include<bakedVertexAnimationDeclaration>
#include<clipPlaneVertexDeclaration>
#include<fogVertexDeclaration>
#ifdef FOG
uniform mat4 view;
#endif
#include<instancesDeclaration>
uniform mat4 viewProjection;
#ifdef MULTIVIEW
uniform mat4 viewProjectionR;
#endif
#if defined(VERTEXCOLOR) || defined(INSTANCESCOLOR) && defined(INSTANCES)
varying vec4 vColor;
#endif
#define CUSTOM_VERTEX_DEFINITIONS
void main(void) {
#define CUSTOM_VERTEX_MAIN_BEGIN
#ifdef VERTEXCOLOR
vec4 colorUpdated=color;
#endif
#include<instancesVertex>
#include<bonesVertex>
#include<bakedVertexAnimation>
vec4 worldPos=finalWorld*vec4(position,1.0);
#ifdef MULTIVIEW
if (gl_ViewID_OVR==0u) {gl_Position=viewProjection*worldPos;} else {gl_Position=viewProjectionR*worldPos;}
#else
gl_Position=viewProjection*worldPos;
#endif
#include<clipPlaneVertex>
#include<fogVertex>
#include<vertexColorMixing>
#define CUSTOM_VERTEX_MAIN_END
}`;e.ShadersStore[i]||(e.ShadersStore[i]=x);g=[r,n,t,a,d,c,l,f,m,s,V];for(let o of g)e.IncludesShadersStore[o.name]||(e.IncludesShadersStore[o.name]=o.shader);G={name:i,shader:x}});export{G as a,w as b};
