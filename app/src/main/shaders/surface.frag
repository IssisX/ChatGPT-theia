#version 450
layout(set=0,binding=0) uniform sampler2D matter;
layout(set=0,binding=1) uniform sampler2D depths;
layout(push_constant) uniform Push { vec4 camera; vec4 options; } pc;
layout(location=0) out vec4 outColor;
const vec3 SUN=vec3(-.43,-.57,.70);
float mapDepth(ivec2 p,ivec2 hi){return texelFetch(depths,clamp(p,ivec2(0),hi),0).r*100.;}
float nearDepth(ivec2 p,ivec2 hi,float z,float reach){
    float d=mapDepth(p,hi);
    return d<99.999 && abs(d-z)<reach ? d : z;
}
void main(){
    ivec2 dims=textureSize(depths,0),p=ivec2(gl_FragCoord.xy),hi=dims-1;
    float z=mapDepth(p,hi);
    if(z>=99.999){outColor=vec4(0,0,0,1);return;}
    vec4 m=texelFetch(matter,p,0);
    // Sample a footprint proportional to the particle scale. Refuse depth across discontinuities
    // so disconnected debris and foreground/background never form an invented bridge.
    float pixel=max(2.*z/(1.85*float(dims.y)),1e-5);
    int s=int(clamp(pc.options.x/max(pixel,1e-5),1.,8.));
    float reach=max(4.*float(s)*pixel,3.*pc.options.x);
    ivec2 dx=ivec2(s,0),dy=ivec2(0,s);
    float l=nearDepth(p-dx,hi,z,reach),r=nearDepth(p+dx,hi,z,reach);
    float u=nearDepth(p-dy,hi,z,reach),d=nearDepth(p+dy,hi,z,reach);
    float lu=nearDepth(p-dx-dy,hi,z,reach),ld=nearDepth(p-dx+dy,hi,z,reach);
    float ru=nearDepth(p+dx-dy,hi,z,reach),rd=nearDepth(p+dx+dy,hi,z,reach);
    vec3 n=normalize(vec3(.25*(ru+2.*r+rd-lu-2.*l-ld),.25*(ld+2.*d+rd-lu-2.*u-ru),2.*float(s)*pixel));
    float light=max(dot(n,normalize(SUN)),0.);
    // The glow is temperature-derived and only occurs on simulated matter.
    vec3 v=m.rgb*(.045+1.45*light)+m.rgb*m.a*1.8;
    v=(v*(2.51*v+.03))/(v*(2.43*v+.59)+.14);
    outColor=vec4(pow(clamp(v,0.,1.),vec3(1./2.2)),1.);
}
