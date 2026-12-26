import{b as a}from"./chunk-WILWGC6A.js";import{b as t}from"./chunk-OYDU2YFL.js";import{a as o,b as i}from"./chunk-4GOEMLPW.js";import{b as r}from"./chunk-OGCPYIWW.js";var e,n,g,s=r(()=>{i();a();t();e="gaussianSplattingFragmentDeclaration",n=`fn gaussianColor(inColor: vec4f,inPosition: vec2f)->vec4f
{var A : f32=-dot(inPosition,inPosition);if (A>-4.0)
{var B: f32=min(1.0,exp(A)*inColor.a);
#include<logDepthFragment>
var color: vec4f=vec4f(inColor.rgb,B);
#ifdef FOG
#include<fogFragment>
#endif
return color;} else {return vec4f(0.0);}}
`;o.IncludesShadersStoreWGSL[e]||(o.IncludesShadersStoreWGSL[e]=n);g={name:e,shader:n}});export{g as a,s as b};
