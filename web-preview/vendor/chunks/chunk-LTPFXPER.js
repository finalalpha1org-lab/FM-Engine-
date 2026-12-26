import{a as e,b as f}from"./chunk-4GOEMLPW.js";import{b as n}from"./chunk-OGCPYIWW.js";var r,o,i,s=n(()=>{f();r="fresnelFunction",o=`#ifdef FRESNEL
fn computeFresnelTerm(viewDirection: vec3f,worldNormal: vec3f,bias: f32,power: f32)->f32
{let fresnelTerm: f32=pow(bias+abs(dot(viewDirection,worldNormal)),power);return clamp(fresnelTerm,0.,1.);}
#endif
`;e.IncludesShadersStoreWGSL[r]||(e.IncludesShadersStoreWGSL[r]=o);i={name:r,shader:o}});export{i as a,s as b};
