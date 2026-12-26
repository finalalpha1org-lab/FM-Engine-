import{a as e,b as i}from"./chunk-4GOEMLPW.js";import{b as r}from"./chunk-OGCPYIWW.js";var o,d,C,n=r(()=>{i();o="vertexColorMixing",d=`#if defined(VERTEXCOLOR) || defined(INSTANCESCOLOR) && defined(INSTANCES)
vColor=vec4(1.0);
#ifdef VERTEXCOLOR
#ifdef VERTEXALPHA
vColor*=colorUpdated;
#else
vColor.rgb*=colorUpdated.rgb;
#endif
#endif
#ifdef INSTANCESCOLOR
vColor*=instanceColor;
#endif
#endif
`;e.IncludesShadersStore[o]||(e.IncludesShadersStore[o]=d);C={name:o,shader:d}});export{C as a,n as b};
