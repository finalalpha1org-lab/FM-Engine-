import{a as t,b as s}from"./chunk-4GOEMLPW.js";import{b as o}from"./chunk-OGCPYIWW.js";var e,r,i,n=o(()=>{s();e="logDepthVertex",r=`#ifdef LOGARITHMICDEPTH
vertexOutputs.vFragmentDepth=1.0+vertexOutputs.position.w;vertexOutputs.position.z=log2(max(0.000001,vertexOutputs.vFragmentDepth))*uniforms.logarithmicDepthConstant;
#endif
`;t.IncludesShadersStoreWGSL[e]||(t.IncludesShadersStoreWGSL[e]=r);i={name:e,shader:r}});export{i as a,n as b};
