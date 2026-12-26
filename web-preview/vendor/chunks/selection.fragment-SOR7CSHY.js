import{a as r,b as l}from"./chunk-GBGSWOFO.js";import{a,b as t}from"./chunk-W2HWRFCM.js";import{a as e,b as f}from"./chunk-4GOEMLPW.js";import{b as o}from"./chunk-OGCPYIWW.js";var n,d,S,A,c=o(()=>{f();l();t();n="selectionPixelShader",d=`#ifdef INSTANCES
flat varying float vSelectionId;
#else
uniform float selectionId;
#endif
#ifdef STORE_CAMERASPACE_Z
varying float vViewPosZ;
#else
varying float vDepthMetric;
#endif
#ifdef ALPHATEST
varying vec2 vUV;uniform sampler2D diffuseSampler;
#endif
#include<clipPlaneFragmentDeclaration>
#define CUSTOM_FRAGMENT_DEFINITIONS
void main(void) {
#define CUSTOM_FRAGMENT_MAIN_BEGIN
#include<clipPlaneFragment>
#ifdef ALPHATEST
if (texture2D(diffuseSampler,vUV).a<0.4)
discard;
#endif
#ifdef INSTANCES
float id=vSelectionId;
#else
float id=selectionId;
#endif
#ifdef STORE_CAMERASPACE_Z
gl_FragColor=vec4(id,vViewPosZ,0.0,1.0);
#else
gl_FragColor=vec4(id,vDepthMetric,0.0,1.0);
#endif
#define CUSTOM_FRAGMENT_MAIN_END
}
`;e.ShadersStore[n]||(e.ShadersStore[n]=d);S=[r,a];for(let i of S)e.IncludesShadersStore[i.name]||(e.IncludesShadersStore[i.name]=i.shader);A={name:n,shader:d}});c();export{A as selectionPixelShader};
