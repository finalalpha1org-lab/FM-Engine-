import{a as e,b as r}from"./chunk-4GOEMLPW.js";import{b as i}from"./chunk-OGCPYIWW.js";var d,n,a,f=i(()=>{r();d="bumpVertexDeclaration",n=`#if defined(BUMP) || defined(BENTNORMAL) || defined(PARALLAX) || defined(CLEARCOAT_BUMP) || defined(ANISOTROPIC)
#if defined(TANGENT) && defined(NORMAL) 
varying mat3 vTBN;
#endif
#endif
`;e.IncludesShadersStore[d]||(e.IncludesShadersStore[d]=n);a={name:d,shader:n}});export{a,f as b};
