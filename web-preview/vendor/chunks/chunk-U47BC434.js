import{a as d,b as S}from"./chunk-AL7FTW4P.js";import{a as e,b as a}from"./chunk-4GOEMLPW.js";import{b as t}from"./chunk-OGCPYIWW.js";var n,i,l,s=t(()=>{a();n="kernelBlurVertex",i="sampleCoord{X}=sampleCenter+delta*KERNEL_OFFSET{X};";e.IncludesShadersStore[n]||(e.IncludesShadersStore[n]=i);l={name:n,shader:i}});var o,c,m,V,u=t(()=>{a();S();s();o="kernelBlurVertexShader",c=`attribute vec2 position;uniform vec2 delta;varying vec2 sampleCenter;
#include<kernelBlurVaryingDeclaration>[0..varyingCount]
const vec2 madd=vec2(0.5,0.5);
#define CUSTOM_VERTEX_DEFINITIONS
void main(void) {
#define CUSTOM_VERTEX_MAIN_BEGIN
sampleCenter=(position*madd+madd);
#include<kernelBlurVertex>[0..varyingCount]
gl_Position=vec4(position,0.0,1.0);
#define CUSTOM_VERTEX_MAIN_END
}`;e.ShadersStore[o]||(e.ShadersStore[o]=c);m=[d,l];for(let r of m)e.IncludesShadersStore[r.name]||(e.IncludesShadersStore[r.name]=r.shader);V={name:o,shader:c}});export{V as a,u as b};
