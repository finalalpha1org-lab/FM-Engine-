import{a as r,b as P}from"./chunk-4GOEMLPW.js";import{b as a}from"./chunk-OGCPYIWW.js";var e,t,n,f=a(()=>{P();e="bayerDitherFunctions",t=`fn bayerDither2(_P: vec2f)->f32 {return ((2.0*_P.y+_P.x+1.0)%(4.0));}
fn bayerDither4(_P: vec2f)->f32 {var P1: vec2f=((_P)%(2.0)); 
var P2: vec2f=floor(0.5*((_P)%(4.0))); 
return 4.0*bayerDither2(P1)+bayerDither2(P2);}
fn bayerDither8(_P: vec2f)->f32 {var P1: vec2f=((_P)%(2.0)); 
var P2: vec2f=floor(0.5 *((_P)%(4.0))); 
var P4: vec2f=floor(0.25*((_P)%(8.0))); 
return 4.0*(4.0*bayerDither2(P1)+bayerDither2(P2))+bayerDither2(P4);}
`;r.IncludesShadersStoreWGSL[e]||(r.IncludesShadersStoreWGSL[e]=t);n={name:e,shader:t}});export{n as a,f as b};
