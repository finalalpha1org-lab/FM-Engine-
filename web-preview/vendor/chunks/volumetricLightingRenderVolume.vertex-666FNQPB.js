import{a as n,b as d}from"./chunk-M3KJKUGY.js";import{a as t,b as c}from"./chunk-PZQB2LKW.js";import{a as e,b as a}from"./chunk-4GOEMLPW.js";import{b as i}from"./chunk-OGCPYIWW.js";var r,s,l,p,S=i(()=>{a();c();d();r="volumetricLightingRenderVolumeVertexShader",s=`#include<sceneUboDeclaration>
#include<meshUboDeclaration>
attribute position : vec3f;varying vWorldPos: vec4f;@vertex
fn main(input : VertexInputs)->FragmentInputs {let worldPos=mesh.world*vec4f(vertexInputs.position,1.0);vertexOutputs.vWorldPos=worldPos;vertexOutputs.position=scene.viewProjection*worldPos;}
`;e.ShadersStoreWGSL[r]||(e.ShadersStoreWGSL[r]=s);l=[t,n];for(let o of l)e.IncludesShadersStoreWGSL[o.name]||(e.IncludesShadersStoreWGSL[o.name]=o.shader);p={name:r,shader:s}});S();export{p as volumetricLightingRenderVolumeVertexShaderWGSL};
