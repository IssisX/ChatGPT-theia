#version 450
layout(set=0,binding=0) uniform sampler2D matter;
layout(set=0,binding=1) uniform sampler2D depths;
layout(push_constant) uniform Push { vec4 camera; vec4 options; } pc;
layout(location=0) out vec4 outColor;
const vec3 SUN=vec3(-.43,-.57,.70);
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
void main(){
    ivec2 dims=textureSize(depths,0),p=ivec2(gl_FragCoord.xy),hi=dims-1;
    float z=mapDepth(p,hi);
    if(z>=99.999){outColor=vec4(0,0,0,1);return;}
    vec4 m=texelFetch(matter,p,0);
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
    float light=max(dot(n,normalize(SUN)),0.);
    // The glow is temperature-derived and only occurs on simulated matter.
    vec3 v=m.rgb*(.035+1.25*light)+m.rgb*m.a*1.8;
    v=(v*(2.51*v+.03))/(v*(2.43*v+.59)+.14);
    outColor=vec4(pow(clamp(v,0.,1.),vec3(1./2.2)),1.);
}
