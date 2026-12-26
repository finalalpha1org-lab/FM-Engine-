import{a as o,b as t}from"./chunk-4GOEMLPW.js";import{b as r}from"./chunk-OGCPYIWW.js";var e,i,s,a=r(()=>{t();e="meshUboDeclaration",i=`#ifdef WEBGL2
uniform mat4 world;uniform float visibility;
#else
layout(std140,column_major) uniform;uniform Mesh
{mat4 world;float visibility;};
#endif
#define WORLD_UBO
`;o.IncludesShadersStore[e]||(o.IncludesShadersStore[e]=i);s={name:e,shader:i}});export{s as a,a as b};
