import{a as g,b as re}from"./chunk-OV23CUSZ.js";import{a as A,b as I}from"./chunk-Q3DOEB4C.js";import{a as U,b}from"./chunk-UIZNHVGG.js";import{a as v,b as V}from"./chunk-3K7OKPUY.js";import{a as u,b as x}from"./chunk-EJ6DT3ND.js";import{a as w,b as $}from"./chunk-PLNPA245.js";import{a as T,b as ee}from"./chunk-T4Z2AYQS.js";import{a as D,b as Y}from"./chunk-AULPQNDK.js";import{a as N,b as Z}from"./chunk-AAKKLLCY.js";import{a as S,b as q}from"./chunk-MJCWJMEA.js";import{a as m,b as X,c as M,d as K}from"./chunk-B5RTCIOZ.js";import{a as p,b as J}from"./chunk-FSWQ5V6Q.js";import{a as h,b as Q}from"./chunk-FWNYLDGV.js";import{a as s,b as F}from"./chunk-ALMVF535.js";import{a as f,b as j}from"./chunk-CSECOJ36.js";import{a as c,b as k}from"./chunk-TKNGI5IH.js";import{a as e,b as o}from"./chunk-4GOEMLPW.js";import{b as r}from"./chunk-OGCPYIWW.js";var t,W,E,L=r(()=>{o();b();I();t="shadowMapVertexDeclaration",W=`#include<sceneVertexDeclaration>
#include<meshVertexDeclaration>
`;e.IncludesShadersStore[t]||(e.IncludesShadersStore[t]=W);E={name:t,shader:W}});var i,P,_,O=r(()=>{o();x();V();i="shadowMapUboDeclaration",P=`layout(std140,column_major) uniform;
#include<sceneUboDeclaration>
#include<meshUboDeclaration>
`;e.IncludesShadersStore[i]||(e.IncludesShadersStore[i]=P);_={name:i,shader:P}});var n,R,y,B=r(()=>{o();n="shadowMapVertexExtraDeclaration",R=`#if SM_NORMALBIAS==1
uniform vec3 lightDataSM;
#endif
uniform vec3 biasAndScaleSM;uniform vec2 depthValuesSM;varying float vDepthMetricSM;
#if SM_USEDISTANCE==1
varying vec3 vPositionWSM;
#endif
#if defined(SM_DEPTHCLAMP) && SM_DEPTHCLAMP==1
varying float zSM;
#endif
`;e.IncludesShadersStore[n]||(e.IncludesShadersStore[n]=R);y={name:n,shader:R}});var d,z,C,G=r(()=>{o();d="shadowMapVertexNormalBias",z=`#if SM_NORMALBIAS==1
#if SM_DIRECTIONINLIGHTDATA==1
vec3 worldLightDirSM=normalize(-lightDataSM.xyz);
#else
vec3 directionToLightSM=lightDataSM.xyz-worldPos.xyz;vec3 worldLightDirSM=normalize(directionToLightSM);
#endif
float ndlSM=dot(vNormalW,worldLightDirSM);float sinNLSM=sqrt(1.0-ndlSM*ndlSM);float normalBiasSM=biasAndScaleSM.y*sinNLSM;
#ifdef SM_NORMALBIAS_TWOSIDED
normalBiasSM*=sign(ndlSM);
#endif
worldPos.xyz-=vNormalW*normalBiasSM;
#endif
`;e.IncludesShadersStore[d]||(e.IncludesShadersStore[d]=z);C={name:d,shader:z}});var l,H,oe,Be,ae=r(()=>{o();F();X();Y();Z();k();b();I();L();x();V();O();B();j();$();ee();q();J();K();G();re();Q();l="shadowMapVertexShader",H=`attribute vec3 position;
#ifdef NORMAL
attribute vec3 normal;
#endif
#include<bonesDeclaration>
#include<bakedVertexAnimationDeclaration>
#include<morphTargetsVertexGlobalDeclaration>
#include<morphTargetsVertexDeclaration>[0..maxSimultaneousMorphTargets]
#ifdef INSTANCES
attribute vec4 world0;attribute vec4 world1;attribute vec4 world2;attribute vec4 world3;
#endif
#include<helperFunctions>
#include<__decl__shadowMapVertex>
#ifdef ALPHATEXTURE
varying vec2 vUV;uniform mat4 diffuseMatrix;
#ifdef UV1
attribute vec2 uv;
#endif
#ifdef UV2
attribute vec2 uv2;
#endif
#endif
#include<shadowMapVertexExtraDeclaration>
#include<clipPlaneVertexDeclaration>
#define CUSTOM_VERTEX_DEFINITIONS
void main(void)
{vec3 positionUpdated=position;
#ifdef UV1
vec2 uvUpdated=uv;
#endif
#ifdef UV2
vec2 uv2Updated=uv2;
#endif
#ifdef NORMAL
vec3 normalUpdated=normal;
#endif
#include<morphTargetsVertexGlobal>
#include<morphTargetsVertex>[0..maxSimultaneousMorphTargets]
#include<instancesVertex>
#include<bonesVertex>
#include<bakedVertexAnimation>
vec4 worldPos=finalWorld*vec4(positionUpdated,1.0);
#ifdef NORMAL
mat3 normWorldSM=mat3(finalWorld);
#if defined(INSTANCES) && defined(THIN_INSTANCES)
vec3 vNormalW=normalUpdated/vec3(dot(normWorldSM[0],normWorldSM[0]),dot(normWorldSM[1],normWorldSM[1]),dot(normWorldSM[2],normWorldSM[2]));vNormalW=normalize(normWorldSM*vNormalW);
#else
#ifdef NONUNIFORMSCALING
normWorldSM=transposeMat3(inverseMat3(normWorldSM));
#endif
vec3 vNormalW=normalize(normWorldSM*normalUpdated);
#endif
#endif
#include<shadowMapVertexNormalBias>
gl_Position=viewProjection*worldPos;
#include<shadowMapVertexMetric>
#ifdef ALPHATEXTURE
#ifdef UV1
vUV=vec2(diffuseMatrix*vec4(uvUpdated,1.0,0.0));
#endif
#ifdef UV2
vUV=vec2(diffuseMatrix*vec4(uv2Updated,1.0,0.0));
#endif
#endif
#include<clipPlaneVertex>
}`;e.ShadersStore[l]||(e.ShadersStore[l]=H);oe=[s,m,D,N,c,U,A,E,u,v,_,y,f,w,T,S,p,M,C,g,h];for(let a of oe)e.IncludesShadersStore[a.name]||(e.IncludesShadersStore[a.name]=a.shader);Be={name:l,shader:H}});export{Be as a,ae as b};
