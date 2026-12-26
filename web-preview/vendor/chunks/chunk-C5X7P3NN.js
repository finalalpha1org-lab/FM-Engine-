import{a,b as l}from"./chunk-TKNGI5IH.js";import{a as e,b as n}from"./chunk-4GOEMLPW.js";import{b as t}from"./chunk-OGCPYIWW.js";var o,i,m,s,S=t(()=>{n();l();o="lodPixelShader",i=`precision highp float;
#ifndef USE_EXACT_SRGB_CONVERSIONS
#define USE_EXACT_SRGB_CONVERSIONS
#endif
#include<helperFunctions>
varying vec2 vUV;uniform sampler2D textureSampler;uniform float lod;uniform vec2 texSize;uniform int gamma; 
void main(void)
{ivec2 textureDimensions=textureSize(textureSampler,0);gl_FragColor=texelFetch(textureSampler,ivec2(vUV*vec2(textureDimensions)),int(lod));if (gamma==0) {gl_FragColor.rgb=pow(gl_FragColor.rgb,vec3(GammaEncodePowerApprox));} else if (gamma==2) {gl_FragColor.rgb=toGammaSpaceExact(gl_FragColor.rgb);}}
`;e.ShadersStore[o]||(e.ShadersStore[o]=i);m=[a];for(let r of m)e.IncludesShadersStore[r.name]||(e.IncludesShadersStore[r.name]=r.shader);s={name:o,shader:i}});export{s as a,S as b};
