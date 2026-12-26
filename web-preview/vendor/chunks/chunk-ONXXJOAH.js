import{a as e,b as d}from"./chunk-4GOEMLPW.js";import{b as a}from"./chunk-OGCPYIWW.js";var r,o,f,l=a(()=>{d();r="decalFragment",o=`#ifdef DECAL
#ifdef GAMMADECAL
decalColor.rgb=toLinearSpace(decalColor.rgb);
#endif
#ifdef DECAL_SMOOTHALPHA
decalColor.a*=decalColor.a;
#endif
surfaceAlbedo.rgb=mix(surfaceAlbedo.rgb,decalColor.rgb,decalColor.a);
#endif
`;e.IncludesShadersStore[r]||(e.IncludesShadersStore[r]=o);f={name:r,shader:o}});export{f as a,l as b};
