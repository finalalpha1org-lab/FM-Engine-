import{a as n,b as S}from"./chunk-4Z2DHZ7A.js";import{a as r,b as f}from"./chunk-UYXBIFUP.js";import{a as l,b as u}from"./chunk-J4JTPIA4.js";import{a as e,b as c}from"./chunk-3K7OKPUY.js";import{a,b as m}from"./chunk-EJ6DT3ND.js";import{a as t,b as d}from"./chunk-4GOEMLPW.js";import{b as p}from"./chunk-OGCPYIWW.js";var o,s,v,I,x=p(()=>{d();f();m();c();S();u();o="gaussianSplattingVoxelVertexShader",s=`#include<__decl__gaussianSplattingVertex>
uniform vec2 dataTextureSize;uniform float alpha;uniform mat4 invWorldScale;uniform mat4 viewMatrix;uniform sampler2D rotationsATexture;uniform sampler2D rotationsBTexture;uniform sampler2D rotationScaleTexture;uniform sampler2D centersTexture;uniform sampler2D colorsTexture;
#if IS_COMPOUND
uniform mat4 partWorld[MAX_PART_COUNT];uniform float partVisibility[MAX_PART_COUNT];uniform sampler2D partIndicesTexture;
#endif
varying vec3 vNormalizedPosition;varying vec3 vNormalizedCenterPosition;varying float vAlpha;varying vec2 vPatchPosition;
#include<gaussianSplatting>
void main(void) {float splatIndex=getSplatIndex(int(position.z+0.5));Splat splat=readSplat(splatIndex);
#if IS_COMPOUND
if (partVisibility[splat.partIndex]==0.0) {gl_Position=vec4(2.0,2.0,2.0,1.0);return;}
mat4 splatWorld=getPartWorld(splat.partIndex);
#else
mat4 splatWorld=world;
#endif
vec4 worldPos=computeVoxelSplatWorldPos(splat.rotationA,splat.rotationB,splat.rotationScale,splat.center.xyz,splatWorld,viewMatrix,invWorldScale,position.xy);gl_Position=viewMatrix*invWorldScale*worldPos;vNormalizedPosition=gl_Position.xyz*0.5+0.5;
#ifdef IS_NDC_HALF_ZRANGE
gl_Position.z=gl_Position.z*0.5+gl_Position.w*0.5;
#endif
vec4 viewCenterPos=viewMatrix*invWorldScale*splatWorld*vec4(splat.center.xyz,1.0);vNormalizedCenterPosition=viewCenterPos.xyz*0.5+0.5;vAlpha=splat.color.w*alpha;
#if IS_COMPOUND
vAlpha*=partVisibility[splat.partIndex];
#endif
vPatchPosition=position.xy;}`;t.ShadersStore[o]||(t.ShadersStore[o]=s);v=[r,a,e,n,l];for(let i of v)t.IncludesShadersStore[i.name]||(t.IncludesShadersStore[i.name]=i.shader);I={name:o,shader:s}});x();export{I as gaussianSplattingVoxelVertexShader};
