import{a as t,b as i}from"./chunk-TKNGI5IH.js";import{a as e,b as n}from"./chunk-4GOEMLPW.js";import{b as l}from"./chunk-OGCPYIWW.js";var o,a,s,m,d=l(()=>{n();i();o="extractHighlightsPixelShader",a=`#include<helperFunctions>
varying vec2 vUV;uniform sampler2D textureSampler;uniform float threshold;uniform float exposure;
#define CUSTOM_FRAGMENT_DEFINITIONS
void main(void) 
{gl_FragColor=texture2D(textureSampler,vUV);float luma=dot(LuminanceEncodeApprox,gl_FragColor.rgb*exposure);gl_FragColor.rgb=step(threshold,luma)*gl_FragColor.rgb;}`;e.ShadersStore[o]||(e.ShadersStore[o]=a);s=[t];for(let r of s)e.IncludesShadersStore[r.name]||(e.IncludesShadersStore[r.name]=r.shader);m={name:o,shader:a}});export{m as a,d as b};
