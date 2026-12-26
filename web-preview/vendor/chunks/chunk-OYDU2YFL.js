import{a as o,b as a}from"./chunk-4GOEMLPW.js";import{b as f}from"./chunk-OGCPYIWW.js";var r,e,t,c=f(()=>{a();r="fogFragment",e=`#ifdef FOG
var fog: f32=CalcFogFactor();
#ifdef PBR
fog=toLinearSpace(fog);
#endif
color= vec4f(mix(uniforms.vFogColor,color.rgb,fog),color.a);
#endif
`;o.IncludesShadersStoreWGSL[r]||(o.IncludesShadersStoreWGSL[r]=e);t={name:r,shader:e}});export{t as a,c as b};
