import{a as t,b as d,c,d as S}from"./chunk-2SUPSCON.js";import{a as o,b as p}from"./chunk-PN5OY7FD.js";import{a as n,b as s}from"./chunk-TKNGI5IH.js";import{a as i,b as m}from"./chunk-4GOEMLPW.js";import{b as a}from"./chunk-OGCPYIWW.js";var r,l,h,x,u=a(()=>{m();s();d();p();S();r="iblDominantDirectionPixelShader",l=`precision highp sampler2D;precision highp samplerCube;
#include<helperFunctions>
#include<importanceSampling>
#include<pbrBRDFFunctions>
#include<hdrFilteringFunctions>
varying vec2 vUV;uniform sampler2D icdfSampler;void main(void) {vec3 lightDir=vec3(0.0,0.0,0.0);for(uint i=0u; i<NUM_SAMPLES; ++i)
{vec2 Xi=hammersley(i,NUM_SAMPLES);vec2 T;T.x=texture2D(icdfSampler,vec2(Xi.x,0.0)).x;T.y=texture2D(icdfSampler,vec2(T.x,Xi.y)).y;vec3 Ls=uv_to_normal(vec2(1.0-fract(T.x+0.25),T.y));lightDir+=Ls;}
lightDir/=float(NUM_SAMPLES);gl_FragColor=vec4(lightDir,1.0);}`;i.ShadersStore[r]||(i.ShadersStore[r]=l);h=[n,t,o,c];for(let e of h)i.IncludesShadersStore[e.name]||(i.IncludesShadersStore[e.name]=e.shader);x={name:r,shader:l}});export{x as a,u as b};
