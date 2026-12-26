import{a as o,b as l,c,d as p}from"./chunk-W5PAQIDM.js";import{a as t,b as m}from"./chunk-X5R6DFZT.js";import{a as n,b as f}from"./chunk-FU2YAVL3.js";import{a as e,b as d}from"./chunk-4GOEMLPW.js";import{b as u}from"./chunk-OGCPYIWW.js";var i,a,S,I,s=u(()=>{d();f();l();m();p();i="hdrIrradianceFilteringPixelShader",a=`#include<helperFunctions>
#include<importanceSampling>
#include<pbrBRDFFunctions>
#include<hdrFilteringFunctions>
var inputTextureSampler: sampler;var inputTexture: texture_cube<f32>;
#ifdef IBL_CDF_FILTERING
var icdfTextureSampler: sampler;var icdfTexture: texture_2d<f32>;
#endif
uniform vFilteringInfo: vec2f;uniform hdrScale: f32;varying direction: vec3f;@fragment
fn main(input: FragmentInputs)->FragmentOutputs {var color: vec3f=irradiance(inputTexture,inputTextureSampler,input.direction,uniforms.vFilteringInfo,0.0,vec3f(1.0),input.direction
#ifdef IBL_CDF_FILTERING
,icdfTexture,icdfTextureSampler
#endif
);fragmentOutputs.color= vec4f(color*uniforms.hdrScale,1.0);}`;e.ShadersStoreWGSL[i]||(e.ShadersStoreWGSL[i]=a);S=[n,o,t,c];for(let r of S)e.IncludesShadersStoreWGSL[r.name]||(e.IncludesShadersStoreWGSL[r.name]=r.shader);I={name:i,shader:a}});export{I as a,s as b};
