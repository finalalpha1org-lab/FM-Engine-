import{a as n,b as i}from"./chunk-TKNGI5IH.js";import{a as e,b as a}from"./chunk-4GOEMLPW.js";import{b as d}from"./chunk-OGCPYIWW.js";var o,t,s,m,c=d(()=>{a();i();o="rgbdDecodePixelShader",t=`varying vec2 vUV;uniform sampler2D textureSampler;
#include<helperFunctions>
#define CUSTOM_FRAGMENT_DEFINITIONS
void main(void) 
{gl_FragColor=vec4(fromRGBD(texture2D(textureSampler,vUV)),1.0);}`;e.ShadersStore[o]||(e.ShadersStore[o]=t);s=[n];for(let r of s)e.IncludesShadersStore[r.name]||(e.IncludesShadersStore[r.name]=r.shader);m={name:o,shader:t}});export{m as a,c as b};
