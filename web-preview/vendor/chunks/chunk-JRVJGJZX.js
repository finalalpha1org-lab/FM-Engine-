import{a as e,b as t}from"./chunk-4GOEMLPW.js";import{b as c}from"./chunk-OGCPYIWW.js";var o,d,i,r=c(()=>{t();o="objectIdFunctions",d=`highp vec4 encodeObjectId(highp float objectId) {
#ifdef PREPASS_OBJECT_ID_R8
return vec4(objectId/255.0,0.0,0.0,1.0);
#else
highp float id=floor(objectId);highp vec3 encodedId=vec3(
floor(mod(id,16777216.0)/65536.0),
floor(mod(id,65536.0)/256.0),
mod(id,256.0)
)/255.0;return vec4(encodedId,step(0.5,id));
#endif
}
`;e.IncludesShadersStore[o]||(e.IncludesShadersStore[o]=d);i={name:o,shader:d}});export{i as a,r as b};
