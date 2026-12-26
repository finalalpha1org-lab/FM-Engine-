import{a as e,b as a}from"./chunk-4GOEMLPW.js";import{b as d}from"./chunk-OGCPYIWW.js";var n,t,o,r=d(()=>{a();n="bumpVertex",t=`#if defined(BUMP) || defined(BENTNORMAL) || defined(PARALLAX) || defined(CLEARCOAT_BUMP) || defined(ANISOTROPIC)
#if defined(TANGENT) && defined(NORMAL)
vec3 tbnNormal=normalize(normalUpdated);vec3 tbnTangent=normalize(tangentUpdated.xyz);vec3 tbnBitangent=cross(tbnNormal,tbnTangent)*tangentUpdated.w;vTBN=mat3(finalWorld)*mat3(tbnTangent,tbnBitangent,tbnNormal);
#endif
#endif
`;e.IncludesShadersStore[n]||(e.IncludesShadersStore[n]=t);o={name:n,shader:t}});export{o as a,r as b};
