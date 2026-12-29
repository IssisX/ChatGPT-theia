#version 450
#extension GL_GOOGLE_include_directive : require
#include "matter_look.glsl"
layout(set=0,binding=0) uniform sampler2D matter;
layout(set=0,binding=1) uniform sampler2D depths;
layout(push_constant) uniform Push { vec4 camera; vec4 options; } pc;
layout(location=0) out vec4 outColor;
float mapDepth(ivec2 p,ivec2 hi){return texelFetch(depths,clamp(p,ivec2(0),hi),0).r*100.;}
float nearDepth(ivec2 p,ivec2 hi,float z,float reach){
    float d=mapDepth(p,hi);
    return d<99.999 && abs(d-z)<reach ? d : -1.;
}
// One-sided derivatives at the rim; only compare depths that actually exist.
float gradient(float neg,float pos,float z){
    if(neg>=0. && pos>=0.)return pos-neg;
    if(pos>=0.)return 2.*(pos-z);
    if(neg>=0.)return 2.*(z-neg);
    return 0.;
}
float paired(float neg,float pos,float fallback){return neg>=0.&&pos>=0.?pos-neg:fallback;}
// Bounded optical spread from the actual HDR emission buffer. Every tap
// samples a rendered particle; no procedural source is drawn in empty space.
vec3 bloomTap(ivec2 p,ivec2 hi){
    vec4 m=texelFetch(matter,clamp(p,ivec2(0),hi),0);
    return max(m.rgb-vec3(.18),vec3(0));
}
vec3 emissionBloom(ivec2 p,ivec2 hi,int size){
    ivec2 x=ivec2(size,0),y=ivec2(0,size);
    vec3 glow=(bloomTap(p+x,hi)+bloomTap(p-x,hi)+bloomTap(p+y,hi)+bloomTap(p-y,hi))*.022;
    x*=2;y*=2;
    glow+=(bloomTap(p+x+y,hi)+bloomTap(p+x-y,hi)+bloomTap(p-x+y,hi)+bloomTap(p-x-y,hi))*.012;
    return glow;
}
void main(){
    ivec2 dims=textureSize(depths,0),p=ivec2(gl_FragCoord.xy),hi=dims-1;
    float z=mapDepth(p,hi);
    int haloSize=int(clamp(float(min(dims.x,dims.y))/130.,3.,8.));
    vec3 bloom=emissionBloom(p,hi,haloSize);
    vec4 m=texelFetch(matter,p,0);
    if(z>=99.999){outColor=vec4(displayMatter(m.rgb+bloom),1);return;}
    // Sample a footprint proportional to the particle scale. Refuse depth across discontinuities
    // so disconnected debris and foreground/background never form an invented bridge.
    float projection=1.85*min(pc.camera.w,1.);
    float pixel=max(2.*z/(projection*float(dims.y)),1e-5);
    int s=int(clamp(2.4*pc.options.x/pixel,2.,16.));
    float reach=max(3.*float(s)*pixel,2.5*pc.options.x);
    ivec2 dx=ivec2(s,0),dy=ivec2(0,s);
    float l=nearDepth(p-dx,hi,z,reach),r=nearDepth(p+dx,hi,z,reach);
    float u=nearDepth(p-dy,hi,z,reach),d=nearDepth(p+dy,hi,z,reach);
    float lu=nearDepth(p-dx-dy,hi,z,reach),ld=nearDepth(p-dx+dy,hi,z,reach);
    float ru=nearDepth(p+dx-dy,hi,z,reach),rd=nearDepth(p+dx+dy,hi,z,reach);
    float sx=gradient(l,r,z),sy=gradient(u,d,z);
    sx=.25*(paired(lu,ru,sx)+2.*sx+paired(ld,rd,sx));
    sy=.25*(paired(lu,ld,sy)+2.*sy+paired(ru,rd,sy));
    // A perspective depth gradient must account for the ray direction away from the optical axis.
    vec2 ray=(2.*(vec2(p)+.5)/vec2(dims)-1.)*vec2(pc.camera.w,1.)/projection;
    vec3 n=normalize(vec3(sx,sy,2.*float(s)*pixel+dot(vec2(sx,sy),ray)));
    uint look=uint(m.a+.5);
    vec3 sun=sunInCamera(pc.camera.x,pc.camera.y);
    vec3 eye=normalize(vec3(-ray,1.));
    vec3 v=shadeMatter(look,m.rgb,n,sun,eye)+bloom;
    outColor=vec4(displayMatter(v),1.);
}
