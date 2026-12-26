import{a as e,b as n}from"./chunk-4GOEMLPW.js";import{b as r}from"./chunk-OGCPYIWW.js";var t,o,h,s=r(()=>{n();t="logDepthVertex",o=`#ifdef LOGARITHMICDEPTH
vFragmentDepth=1.0+gl_Position.w;gl_Position.z=log2(max(0.000001,vFragmentDepth))*logarithmicDepthConstant;
#endif
`;e.IncludesShadersStore[t]||(e.IncludesShadersStore[t]=o);h={name:t,shader:o}});export{h as a,s as b};
