import{a,b as n}from"./chunk-TKNGI5IH.js";import{a as e,b as l}from"./chunk-4GOEMLPW.js";import{b as t}from"./chunk-OGCPYIWW.js";var o,i,m,S,c=t(()=>{l();n();o="lod3DPixelShader",i=`precision highp float;precision highp sampler3D;
#ifndef USE_EXACT_SRGB_CONVERSIONS
#define USE_EXACT_SRGB_CONVERSIONS
#endif
#include<helperFunctions>
varying vec2 vUV;uniform sampler3D textureSampler;uniform float lod;uniform float slice;uniform int gamma; 
void main(void)
{ivec3 textureCoordinates=ivec3(vUV*vec2(textureSize(textureSampler,0).xy),int(slice));gl_FragColor=texelFetch(textureSampler,textureCoordinates,int(lod));if (gamma==0) {gl_FragColor.rgb=pow(gl_FragColor.rgb,vec3(GammaEncodePowerApprox));} else if (gamma==2) {gl_FragColor.rgb=toGammaSpaceExact(gl_FragColor.rgb);}}
`;e.ShadersStore[o]||(e.ShadersStore[o]=i);m=[a];for(let r of m)e.IncludesShadersStore[r.name]||(e.IncludesShadersStore[r.name]=r.shader);S={name:o,shader:i}});c();export{S as lod3DPixelShader};
