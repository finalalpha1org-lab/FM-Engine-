import{a as e,b as g}from"./chunk-4GOEMLPW.js";import{b as n}from"./chunk-OGCPYIWW.js";var a,r,t,i=n(()=>{g();a="areaLightTextureProcessingPixelShader",r=`uniform sampler2D textureSampler;uniform vec2 scalingRange;varying vec2 vUV;void main(void)
{float x=(vUV.x-scalingRange.x)/(scalingRange.y-scalingRange.x);float y=(vUV.y-scalingRange.x)/(scalingRange.y-scalingRange.x);vec2 scaledUV=vec2(x,y);gl_FragColor=texture2D(textureSampler,scaledUV);}
`;e.ShadersStore[a]||(e.ShadersStore[a]=r);t={name:a,shader:r}});export{t as a,i as b};
