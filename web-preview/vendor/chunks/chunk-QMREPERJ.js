import{a as n,b as i}from"./chunk-TKNGI5IH.js";import{a as e,b as a}from"./chunk-4GOEMLPW.js";import{b as d}from"./chunk-OGCPYIWW.js";var o,t,s,m,S=d(()=>{a();i();o="rgbdEncodePixelShader",t=`varying vec2 vUV;uniform sampler2D textureSampler;
#include<helperFunctions>
#define CUSTOM_FRAGMENT_DEFINITIONS
void main(void) 
{gl_FragColor=toRGBD(texture2D(textureSampler,vUV).rgb);}`;e.ShadersStore[o]||(e.ShadersStore[o]=t);s=[n];for(let r of s)e.IncludesShadersStore[r.name]||(e.IncludesShadersStore[r.name]=r.shader);m={name:o,shader:t}});export{m as a,S as b};
