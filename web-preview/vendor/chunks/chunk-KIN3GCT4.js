import{a as e,b as t}from"./chunk-4GOEMLPW.js";import{b as n}from"./chunk-OGCPYIWW.js";var r,o,a,l=n(()=>{t();r="fresnelFunction",o=`#ifdef FRESNEL
float computeFresnelTerm(vec3 viewDirection,vec3 worldNormal,float bias,float power)
{float fresnelTerm=pow(bias+abs(dot(viewDirection,worldNormal)),power);return clamp(fresnelTerm,0.,1.);}
#endif
`;e.IncludesShadersStore[r]||(e.IncludesShadersStore[r]=o);a={name:r,shader:o}});export{a,l as b};
