import{a as o,b as t}from"./chunk-4GOEMLPW.js";import{b as f}from"./chunk-OGCPYIWW.js";var e,r,n,a=f(()=>{t();e="fogFragment",r=`#ifdef FOG
float fog=CalcFogFactor();
#ifdef PBR
fog=toLinearSpace(fog);
#endif
color.rgb=mix(vFogColor,color.rgb,fog);
#endif
`;o.IncludesShadersStore[e]||(o.IncludesShadersStore[e]=r);n={name:e,shader:r}});export{n as a,a as b};
