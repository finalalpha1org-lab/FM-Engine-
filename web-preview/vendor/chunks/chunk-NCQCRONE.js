import{a as e,b as s}from"./chunk-4GOEMLPW.js";import{b as r}from"./chunk-OGCPYIWW.js";var o,t,f,d=r(()=>{s();o="fogVertex",t=`#ifdef FOG
#ifdef SCENE_UBO
vertexOutputs.vFogDistance=(scene.view*worldPos).xyz;
#else
vertexOutputs.vFogDistance=(uniforms.view*worldPos).xyz;
#endif
#endif
`;e.IncludesShadersStoreWGSL[o]||(e.IncludesShadersStoreWGSL[o]=t);f={name:o,shader:t}});export{f as a,d as b};
