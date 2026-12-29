#version 450
struct Particle { vec4 pos; vec4 vel; vec4 therm; vec4 home; };
layout(std430,set=0,binding=0) readonly buffer Particles { Particle p[]; };
layout(std430,set=0,binding=1) readonly buffer ReplayEndpoint { Particle endpoint[]; };
layout(push_constant) uniform Push { vec4 cam; vec4 opts; } pc;
layout(location=0) out vec2 uv;
layout(location=1) out vec3 color;
layout(location=2) out float brightness;
const vec2 corners[6]=vec2[6](vec2(-1,-1),vec2(1,-1),vec2(-1,1),vec2(-1,1),vec2(1,-1),vec2(1,1));
void main(){
    Particle q=p[gl_InstanceIndex];
    if(pc.opts.z>0.){Particle next=endpoint[gl_InstanceIndex];q.pos.xyz=mix(q.pos.xyz,next.pos.xyz,pc.opts.z);q.vel.xyz=mix(q.vel.xyz,next.vel.xyz,pc.opts.z);q.therm.xyz=mix(q.therm.xyz,next.therm.xyz,pc.opts.z);}
    vec3 x=q.pos.xyz; float yaw=pc.cam.x,pitch=pc.cam.y;
    float cy=cos(yaw),sy=sin(yaw),ct=cos(pitch),st=sin(pitch);
    vec3 r=vec3(cy,0.,-sy), up=vec3(sy*st,ct,cy*st), f=vec3(sy*ct,-st,cy*ct);
    float z=pc.cam.z-dot(x,f);float asp=pc.cam.w;
    uv=corners[gl_VertexIndex];
    float size=pc.opts.x*1.25;
    vec2 pos=vec2(dot(x,r)/asp,dot(x,up))*1.85/max(z,.1);
    vec2 wide=vec2(size/asp,size)*1.85/max(z,.1);
    gl_Position=vec4(pos+uv*wide,clamp(z/100.,0.,1.),1.);
    if(z<.15)gl_Position=vec4(3.,3.,1.,1.);
    float t=q.therm.z, iron=q.therm.w;
    float heat=smoothstep(1200.,6500.,t);
    vec3 hot=mix(vec3(.32,.055,.02),vec3(1.,.82,.4),heat);
    vec3 cool=mix(vec3(.115,.15,.18),vec3(.22,.092,.06),iron);
    if(pc.opts.y<.5){color=mix(cool,hot,smoothstep(1200.,3200.,t));brightness=.35+1.3*heat;}
    else if(pc.opts.y<1.5){color=mix(vec3(.10,.58,.86),vec3(.94,.36,.13),iron);brightness=.9;}
    else if(pc.opts.y<2.5){color=mix(vec3(.18,.31,.83),vec3(1.,.57,.09),clamp(length(q.vel.xyz)/2.,0.,1.));brightness=1.;}
    else {color=mix(vec3(.11,.45,.72),vec3(1.,.27,.05),smoothstep(2100.,3800.,t));brightness=.9;}
}
