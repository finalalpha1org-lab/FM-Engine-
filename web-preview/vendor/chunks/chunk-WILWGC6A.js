import{a as t,b as o}from"./chunk-4GOEMLPW.js";import{b as n}from"./chunk-OGCPYIWW.js";var e,r,g,a=n(()=>{o();e="logDepthFragment",r=`#ifdef LOGARITHMICDEPTH
fragmentOutputs.fragDepth=log2(fragmentInputs.vFragmentDepth)*uniforms.logarithmicDepthConstant*0.5;
#endif
`;t.IncludesShadersStoreWGSL[e]||(t.IncludesShadersStoreWGSL[e]=r);g={name:e,shader:r}});export{g as a,a as b};
