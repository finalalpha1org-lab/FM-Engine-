import{a as t,b as u,c,d as s}from"./chunk-2SUPSCON.js";import{a as o,b as m}from"./chunk-PN5OY7FD.js";import{a as n,b as f}from"./chunk-TKNGI5IH.js";import{a as r,b as l}from"./chunk-4GOEMLPW.js";import{b as a}from"./chunk-OGCPYIWW.js";var i,d,F,x,p=a(()=>{l();f();u();m();s();i="hdrIrradianceFilteringPixelShader",d=`#include<helperFunctions>
#include<importanceSampling>
#include<pbrBRDFFunctions>
#include<hdrFilteringFunctions>
uniform samplerCube inputTexture;
#ifdef IBL_CDF_FILTERING
uniform sampler2D icdfTexture;
#endif
uniform vec2 vFilteringInfo;uniform float hdrScale;varying vec3 direction;void main() {vec3 color=irradiance(inputTexture,direction,vFilteringInfo,0.0,vec3(1.0),direction
#ifdef IBL_CDF_FILTERING
,icdfTexture
#endif
);gl_FragColor=vec4(color*hdrScale,1.0);}`;r.ShadersStore[i]||(r.ShadersStore[i]=d);F=[n,t,o,c];for(let e of F)r.IncludesShadersStore[e.name]||(r.IncludesShadersStore[e.name]=e.shader);x={name:i,shader:d}});export{x as a,p as b};
