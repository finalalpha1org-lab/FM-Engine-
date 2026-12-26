import{a,b as l}from"./chunk-TKNGI5IH.js";import{a as e,b as d}from"./chunk-4GOEMLPW.js";import{b as n}from"./chunk-OGCPYIWW.js";var o,i,s,f,t=n(()=>{d();l();o="layerPixelShader",i=`varying vec2 vUV;uniform sampler2D textureSampler;uniform vec4 color;
#include<helperFunctions>
#define CUSTOM_FRAGMENT_DEFINITIONS
void main(void) {
#define CUSTOM_FRAGMENT_MAIN_BEGIN
vec4 baseColor=texture2D(textureSampler,vUV);
#if defined(CONVERT_TO_GAMMA)
baseColor.rgb=toGammaSpace(baseColor.rgb);
#elif defined(CONVERT_TO_LINEAR)
baseColor.rgb=toLinearSpace(baseColor.rgb);
#endif
#ifdef ALPHATEST
if (baseColor.a<0.4)
discard;
#endif
gl_FragColor=baseColor*color;
#define CUSTOM_FRAGMENT_MAIN_END
}`;e.ShadersStore[o]||(e.ShadersStore[o]=i);s=[a];for(let r of s)e.IncludesShadersStore[r.name]||(e.IncludesShadersStore[r.name]=r.shader);f={name:o,shader:i}});export{f as a,t as b};
