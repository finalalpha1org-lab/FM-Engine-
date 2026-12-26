import{a as l,b as i}from"./chunk-TKNGI5IH.js";import{a as e,b as n}from"./chunk-4GOEMLPW.js";import{b as c}from"./chunk-OGCPYIWW.js";var r,t,a,S,d=c(()=>{n();i();r="copyTextureToTexturePixelShader",t=`uniform float conversion;uniform sampler2D textureSampler;uniform float lodLevel;varying vec2 vUV;
#include<helperFunctions>
void main(void) 
{
#ifdef NO_SAMPLER
vec4 color=texelFetch(textureSampler,ivec2(gl_FragCoord.xy),0);
#else
vec4 color=textureLod(textureSampler,vUV,lodLevel);
#endif
#ifdef DEPTH_TEXTURE
gl_FragDepth=color.r;
#else
if (conversion==1.) {color=toLinearSpace(color);} else if (conversion==2.) {color=toGammaSpace(color);}
gl_FragColor=color;
#endif
}
`;e.ShadersStore[r]||(e.ShadersStore[r]=t);a=[l];for(let o of a)e.IncludesShadersStore[o.name]||(e.IncludesShadersStore[o.name]=o.shader);S={name:r,shader:t}});export{S as a,d as b};
