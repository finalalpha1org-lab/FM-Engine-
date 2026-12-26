import{a as t,b as f}from"./chunk-I2WMWQJU.js";import{a as e,b as d}from"./chunk-4GOEMLPW.js";import{b as n}from"./chunk-OGCPYIWW.js";var r,a,l,s=n(()=>{d();r="boundingBoxRendererVertexDeclaration",a=`uniform mat4 world;uniform mat4 viewProjection;
#ifdef MULTIVIEW
uniform mat4 viewProjectionR;
#endif
`;e.IncludesShadersStore[r]||(e.IncludesShadersStore[r]=a);l={name:r,shader:a}});var i,c,S,x,u=n(()=>{d();s();f();i="boundingBoxRendererVertexShader",c=`attribute vec3 position;
#include<__decl__boundingBoxRendererVertex>
#ifdef INSTANCES
attribute vec4 world0;attribute vec4 world1;attribute vec4 world2;attribute vec4 world3;
#endif
#define CUSTOM_VERTEX_DEFINITIONS
void main(void) {
#define CUSTOM_VERTEX_MAIN_BEGIN
#ifdef INSTANCES
mat4 finalWorld=mat4(world0,world1,world2,world3);vec4 worldPos=finalWorld*vec4(position,1.0);
#else
vec4 worldPos=world*vec4(position,1.0);
#endif
#ifdef MULTIVIEW
if (gl_ViewID_OVR==0u) {gl_Position=viewProjection*worldPos;} else {gl_Position=viewProjectionR*worldPos;}
#else
gl_Position=viewProjection*worldPos;
#endif
#define CUSTOM_VERTEX_MAIN_END
}
`;e.ShadersStore[i]||(e.ShadersStore[i]=c);S=[l,t];for(let o of S)e.IncludesShadersStore[o.name]||(e.IncludesShadersStore[o.name]=o.shader);x={name:i,shader:c}});export{x as a,u as b};
