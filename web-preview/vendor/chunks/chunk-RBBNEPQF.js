import{a as P,b as C}from"./chunk-PLI4XIJQ.js";import{a as S,b as p}from"./chunk-3K7OKPUY.js";import{a as m,b as f}from"./chunk-EJ6DT3ND.js";import{a as x,b as A}from"./chunk-EOGVWEWP.js";import{a as l,b as N}from"./chunk-CDXR6QAE.js";import{a as d,b as _}from"./chunk-MJCWJMEA.js";import{a as s,b as L}from"./chunk-FWNYLDGV.js";import{a as c,b as E}from"./chunk-CSECOJ36.js";import{a as e,b as r}from"./chunk-4GOEMLPW.js";import{b as i}from"./chunk-OGCPYIWW.js";var n,D,u,v=i(()=>{r();n="lineVertexDeclaration",D=`uniform mat4 viewProjection;
#define ADDITIONAL_VERTEX_DECLARATION
`;e.IncludesShadersStore[n]||(e.IncludesShadersStore[n]=D);u={name:n,shader:D}});var t,h,w,I=i(()=>{r();f();p();t="lineUboDeclaration",h=`layout(std140,column_major) uniform;
#include<sceneUboDeclaration>
#include<meshUboDeclaration>
`;e.IncludesShadersStore[t]||(e.IncludesShadersStore[t]=h);w={name:t,shader:h}});var a,V,T,K,U=i(()=>{r();v();f();p();I();N();E();A();_();L();C();a="lineVertexShader",V=`#include<__decl__lineVertex>
#include<instancesDeclaration>
#include<clipPlaneVertexDeclaration>
attribute vec3 position;attribute vec4 normal;uniform float width;uniform float aspectRatio;
#include<logDepthDeclaration>
#define CUSTOM_VERTEX_DEFINITIONS
void main(void) {
#define CUSTOM_VERTEX_MAIN_BEGIN
#include<instancesVertex>
mat4 worldViewProjection=viewProjection*finalWorld;vec4 viewPosition=worldViewProjection*vec4(position,1.0);vec4 viewPositionNext=worldViewProjection*vec4(normal.xyz,1.0);vec2 currentScreen=viewPosition.xy/viewPosition.w;vec2 nextScreen=viewPositionNext.xy/viewPositionNext.w;currentScreen.x*=aspectRatio;nextScreen.x*=aspectRatio;vec2 dir=normalize(nextScreen-currentScreen);vec2 normalDir=vec2(-dir.y,dir.x);normalDir*=width/2.0;normalDir.x/=aspectRatio;vec4 offset=vec4(normalDir*normal.w,0.0,0.0);gl_Position=viewPosition+offset;
#if defined(CLIPPLANE) || defined(CLIPPLANE2) || defined(CLIPPLANE3) || defined(CLIPPLANE4) || defined(CLIPPLANE5) || defined(CLIPPLANE6)
vec4 worldPos=finalWorld*vec4(position,1.0);
#include<clipPlaneVertex>
#endif
#include<logDepthVertex>
#define CUSTOM_VERTEX_MAIN_END
}`;e.ShadersStore[a]||(e.ShadersStore[a]=V);T=[u,m,S,w,l,c,x,d,s,P];for(let o of T)e.IncludesShadersStore[o.name]||(e.IncludesShadersStore[o.name]=o.shader);K={name:a,shader:V}});export{K as a,U as b};
