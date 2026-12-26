import{a as e,b as r}from"./chunk-4GOEMLPW.js";import{b as n}from"./chunk-OGCPYIWW.js";var o,t,c,i=n(()=>{r();o="sceneUboDeclaration",t=`layout(std140,column_major) uniform;uniform Scene {mat4 viewProjection;
#ifdef MULTIVIEW
mat4 viewProjectionR;
#endif 
mat4 view;mat4 projection;vec4 vEyePosition;mat4 inverseProjection;};
`;e.IncludesShadersStore[o]||(e.IncludesShadersStore[o]=t);c={name:o,shader:t}});export{c as a,i as b};
