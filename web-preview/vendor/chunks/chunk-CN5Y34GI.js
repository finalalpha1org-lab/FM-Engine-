import{a as e,b as r}from"./chunk-4GOEMLPW.js";import{b as i}from"./chunk-OGCPYIWW.js";var t,n,S,s=i(()=>{r();t="gaussianPointSplattingBlitVertexShader",n=`attribute position: vec3f;varying vScreenUv: vec2f;
#define CUSTOM_VERTEX_DEFINITIONS
@vertex
fn main(input : VertexInputs)->FragmentInputs {
#define CUSTOM_VERTEX_MAIN_BEGIN
vertexOutputs.position=vec4f(vertexInputs.position.xy,0.0,1.0);vertexOutputs.vScreenUv=vertexInputs.position.xy*0.5+vec2f(0.5,0.5);
#define CUSTOM_VERTEX_MAIN_END
}
`;e.ShadersStoreWGSL[t]||(e.ShadersStoreWGSL[t]=n);S={name:t,shader:n}});export{S as a,s as b};
