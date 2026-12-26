import{a as t,b as s,c,d as h}from"./chunk-2SUPSCON.js";import{a as o,b as u}from"./chunk-PN5OY7FD.js";import{a as n,b as m}from"./chunk-TKNGI5IH.js";import{a as r,b as d}from"./chunk-4GOEMLPW.js";import{b as l}from"./chunk-OGCPYIWW.js";var i,a,p,I,f=l(()=>{d();m();s();u();h();i="hdrFilteringPixelShader",a=`#include<helperFunctions>
#include<importanceSampling>
#include<pbrBRDFFunctions>
#include<hdrFilteringFunctions>
uniform float alphaG;uniform samplerCube inputTexture;uniform vec2 vFilteringInfo;uniform float hdrScale;varying vec3 direction;void main() {vec3 color=radiance(alphaG,inputTexture,direction,vFilteringInfo);gl_FragColor=vec4(color*hdrScale,1.0);}`;r.ShadersStore[i]||(r.ShadersStore[i]=a);p=[n,t,o,c];for(let e of p)r.IncludesShadersStore[e.name]||(r.IncludesShadersStore[e.name]=e.shader);I={name:i,shader:a}});export{I as a,f as b};
