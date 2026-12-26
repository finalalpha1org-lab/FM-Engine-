import{a as i,b as m}from"./chunk-I2WMWQJU.js";import{a as e,b as a}from"./chunk-4GOEMLPW.js";import{b as d}from"./chunk-OGCPYIWW.js";var o,t,c,s=d(()=>{a();o="boundingBoxRendererFragmentDeclaration",t=`uniform vec4 color;
`;e.IncludesShadersStore[o]||(e.IncludesShadersStore[o]=t);c={name:o,shader:t}});var n,S,l,I,u=d(()=>{a();s();m();n="boundingBoxRendererPixelShader",S=`#include<__decl__boundingBoxRendererFragment>
#define CUSTOM_FRAGMENT_DEFINITIONS
void main(void) {
#define CUSTOM_FRAGMENT_MAIN_BEGIN
gl_FragColor=color;
#define CUSTOM_FRAGMENT_MAIN_END
}`;e.ShadersStore[n]||(e.ShadersStore[n]=S);l=[c,i];for(let r of l)e.IncludesShadersStore[r.name]||(e.IncludesShadersStore[r.name]=r.shader);I={name:n,shader:S}});export{I as a,u as b};
