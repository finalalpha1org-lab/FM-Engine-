import{a as o,b as u}from"./chunk-LFZO7YCJ.js";import{a as t,b as e}from"./chunk-4GOEMLPW.js";import{b as n}from"./chunk-OGCPYIWW.js";var r,i,d,S,s=n(()=>{e();u();r="gpsPartitionComputeShader",i=`#include<gaussianPointSplatting>
@group(0) @binding(0) var<storage,read> cdf : array<u32>;@group(0) @binding(1) var<storage,read> pointCount : array<u32>;@group(0) @binding(2) var<storage,read_write> partTable : array<u32>;fn gpsFindGaussian(p : u32,count : u32)->u32 {var lo=0u;var hi=count;loop {if (lo+1u>=hi) {break;}
let mid=(lo+hi)>>1u;if (cdf[mid]<=p) {lo=mid;} else {hi=mid;}}
return lo;}
@compute @workgroup_size(256,1,1)
fn main(@builtin(global_invocation_id) gid : vec3u) {let k=gid.x;if (k>GPS_PARTITION_BUCKETS) {return;}
let total=pointCount[0];let count=arrayLength(&cdf);if (total==0u || count==0u) {partTable[k]=0u;return;}
var pk=u32(f32(k)/f32(GPS_PARTITION_BUCKETS)*f32(total));if (pk>total-1u) {pk=total-1u;}
partTable[k]=gpsFindGaussian(pk,count);}
`;t.ShadersStoreWGSL[r]||(t.ShadersStoreWGSL[r]=i);d=[o];for(let a of d)t.IncludesShadersStoreWGSL[a.name]||(t.IncludesShadersStoreWGSL[a.name]=a.shader);S={name:r,shader:i}});export{S as a,s as b};
