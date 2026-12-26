import{a as e,b as r}from"./chunk-4GOEMLPW.js";import{b as i}from"./chunk-OGCPYIWW.js";var d,n,t,f=i(()=>{r();d="bumpVertexDeclaration",n=`#if defined(BUMP) || defined(BENTNORMAL) || defined(PARALLAX) || defined(CLEARCOAT_BUMP) || defined(ANISOTROPIC)
#if defined(TANGENT) && defined(NORMAL) 
varying vTBN0: vec3f;varying vTBN1: vec3f;varying vTBN2: vec3f;
#endif
#endif
`;e.IncludesShadersStoreWGSL[d]||(e.IncludesShadersStoreWGSL[d]=n);t={name:d,shader:n}});export{t as a,f as b};
