import{a as i,b as a}from"./chunk-TKNGI5IH.js";import{a as e,b as l}from"./chunk-4GOEMLPW.js";import{b as c}from"./chunk-OGCPYIWW.js";var r,n,t,m,d=c(()=>{l();a();r="iblScaledLuminancePixelShader",n=`precision highp sampler2D;precision highp samplerCube;
#include<helperFunctions>
varying vec2 vUV;
#ifdef IBL_USE_CUBE_MAP
uniform samplerCube iblSource;
#else
uniform sampler2D iblSource;
#endif
uniform int iblWidth;uniform int iblHeight;float fetchLuminance(vec2 coords) {
#ifdef IBL_USE_CUBE_MAP
vec3 direction=equirectangularToCubemapDirection(coords);vec3 color=textureCubeLodEXT(iblSource,direction,0.0).rgb;
#else
vec3 color=textureLod(iblSource,coords,0.0).rgb;
#endif
return dot(color,LuminanceEncodeApprox);}
void main(void) {float deform=sin(vUV.y*PI);float luminance=fetchLuminance(vUV);gl_FragColor=vec4(vec3(deform*luminance),1.0);}`;e.ShadersStore[r]||(e.ShadersStore[r]=n);t=[i];for(let o of t)e.IncludesShadersStore[o.name]||(e.IncludesShadersStore[o.name]=o.shader);m={name:r,shader:n}});export{m as a,d as b};
