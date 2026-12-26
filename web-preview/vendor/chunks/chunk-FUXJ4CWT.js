import{a as n,b as m}from"./chunk-MPUAFVAV.js";import{a as o,b as d}from"./chunk-E3QBPTBY.js";import{a as s,b as l}from"./chunk-TKNGI5IH.js";import{a as e,b as c}from"./chunk-4GOEMLPW.js";import{b as a}from"./chunk-OGCPYIWW.js";var i,t,u,h,g=a(()=>{c();m();l();d();i="imageProcessingPixelShader",t=`varying vec2 vUV;uniform sampler2D textureSampler;
#include<imageProcessingDeclaration>
#include<helperFunctions>
#include<imageProcessingFunctions>
#define CUSTOM_FRAGMENT_DEFINITIONS
void main(void)
{vec4 result=texture2D(textureSampler,vUV);result.rgb=max(result.rgb,vec3(0.));
#ifdef IMAGEPROCESSING
#ifndef FROMLINEARSPACE
result.rgb=toLinearSpace(result.rgb);
#endif
result=applyImageProcessing(result);
#else
#ifdef FROMLINEARSPACE
result=applyImageProcessing(result);
#endif
#endif
gl_FragColor=result;}`;e.ShadersStore[i]||(e.ShadersStore[i]=t);u=[n,s,o];for(let r of u)e.IncludesShadersStore[r.name]||(e.IncludesShadersStore[r.name]=r.shader);h={name:i,shader:t}});export{h as a,g as b};
