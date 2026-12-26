import{b as i}from"./chunk-5N2CJEAI.js";import{b as a}from"./chunk-BS3RCCFA.js";import{a as o,b as t}from"./chunk-4GOEMLPW.js";import{b as n}from"./chunk-OGCPYIWW.js";var e,r,g,l=n(()=>{t();i();a();e="gaussianSplattingFragmentDeclaration",r=`vec4 gaussianColor(vec4 inColor)
{float A=-dot(vPosition,vPosition);if (A<-4.0) discard;float B=min(1.0,exp(A)*inColor.a);
#include<logDepthFragment>
vec3 color=inColor.rgb;
#ifdef FOG
#include<fogFragment>
#endif
return vec4(color,B);}
`;o.IncludesShadersStore[e]||(o.IncludesShadersStore[e]=r);g={name:e,shader:r}});export{g as a,l as b};
