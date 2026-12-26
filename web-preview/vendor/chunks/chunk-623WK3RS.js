import{a,b as l}from"./chunk-TKNGI5IH.js";import{a as e,b as i}from"./chunk-4GOEMLPW.js";import{b as t}from"./chunk-OGCPYIWW.js";var o,n,d,S,g=t(()=>{i();l();o="grainPixelShader",n=`#include<helperFunctions>
uniform sampler2D textureSampler; 
uniform float intensity;uniform float animatedSeed;varying vec2 vUV;
#define CUSTOM_FRAGMENT_DEFINITIONS
void main(void)
{gl_FragColor=texture2D(textureSampler,vUV);vec2 seed=vUV*(animatedSeed);float grain=dither(seed,intensity);float lum=getLuminance(gl_FragColor.rgb);float grainAmount=(cos(-PI+(lum*PI*2.))+1.)/2.;gl_FragColor.rgb+=grain*grainAmount;gl_FragColor.rgb=max(gl_FragColor.rgb,0.0);}`;e.ShadersStore[o]||(e.ShadersStore[o]=n);d=[a];for(let r of d)e.IncludesShadersStore[r.name]||(e.IncludesShadersStore[r.name]=r.shader);S={name:o,shader:n}});export{S as a,g as b};
