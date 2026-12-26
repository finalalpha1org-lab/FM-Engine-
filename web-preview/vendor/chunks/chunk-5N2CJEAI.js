import{a as e,b as n}from"./chunk-4GOEMLPW.js";import{b as o}from"./chunk-OGCPYIWW.js";var t,r,g,a=o(()=>{n();t="logDepthFragment",r=`#ifdef LOGARITHMICDEPTH
gl_FragDepthEXT=log2(vFragmentDepth)*logarithmicDepthConstant*0.5;
#endif
`;e.IncludesShadersStore[t]||(e.IncludesShadersStore[t]=r);g={name:t,shader:r}});export{g as a,a as b};
