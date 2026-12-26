import{a as i,b as d}from"./chunk-LBCMV6VK.js";import{a as r,b as t}from"./chunk-4GOEMLPW.js";import{b as o}from"./chunk-OGCPYIWW.js";var e,n,S,g,s=o(()=>{t();d();e="gpsScanAddComputeShader",n=`#include<gaussianPointSplattingScan>
@group(0) @binding(0) var<storage,read_write> cdf : array<u32>;@group(0) @binding(1) var<storage,read> blockSums : array<u32>;@compute @workgroup_size(256,1,1)
fn main(@builtin(global_invocation_id) gid : vec3u) {let i=gid.y*65535u*256u+gid.x;if (i>=arrayLength(&cdf)) {return;}
cdf[i]=gpsSaturatingAdd(cdf[i],blockSums[i/512u]);}
`;r.ShadersStoreWGSL[e]||(r.ShadersStoreWGSL[e]=n);S=[i];for(let a of S)r.IncludesShadersStoreWGSL[a.name]||(r.IncludesShadersStoreWGSL[a.name]=a.shader);g={name:e,shader:n}});export{g as a,s as b};
