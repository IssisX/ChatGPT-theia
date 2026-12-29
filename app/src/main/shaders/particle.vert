#version 450
#extension GL_GOOGLE_include_directive : require
#include "phase.glsl"
#include "matter_look.glsl"
struct Particle { vec4 pos; vec4 vel; vec4 therm; vec4 home; float coolingResidual; float lastShockTime; float shockHeat; uint clumpId; };
layout(std430,set=0,binding=0) readonly buffer Particles { Particle p[]; };
layout(std430,set=0,binding=1) readonly buffer ReplayEndpoint { Particle endpoint[]; };
layout(push_constant) uniform Push { vec4 cam; vec4 opts; vec4 effect; } pc;
layout(location=0) out vec2 uv;
layout(location=1) out vec3 color;
layout(location=2) out float brightness;
layout(location=3) flat out vec3 shape; // center depth, radius, surface-buffer flag
layout(location=4) flat out float clipDepth; // -1 = full view; otherwise camera-facing plane through origin
layout(location=5) flat out vec3 fixedSun;
layout(location=6) flat out uint lookCode;
layout(location=7) flat out uint opticalPass;
const vec2 corners[6]=vec2[6](vec2(-1,-1),vec2(1,-1),vec2(-1,1),vec2(-1,1),vec2(1,-1),vec2(1,1));
void main(){
    Particle q=p[gl_InstanceIndex];uint flags=uint(pc.opts.y+.5);uint view=flags&7u;bool cut=(flags&8u)!=0u;
    bool showShock=(flags&16u)!=0u;
    if(pc.opts.z>0.){Particle next=endpoint[gl_InstanceIndex];q.pos.xyz=mix(q.pos.xyz,next.pos.xyz,pc.opts.z);q.vel.xyz=mix(q.vel.xyz,next.vel.xyz,pc.opts.z);q.therm.xyz=mix(q.therm.xyz,next.therm.xyz,pc.opts.z);
        // A later endpoint may contain a shock that has not happened at the
        // viewed time. Never interpolate a shock timestamp or invent its heat.
        if(showShock&&next.lastShockTime>=0.&&next.lastShockTime<=pc.effect.x&&next.lastShockTime>q.lastShockTime){q.lastShockTime=next.lastShockTime;q.shockHeat=next.shockHeat;}}
    vec3 x=q.pos.xyz-vec3(pc.effect.w,0.,0.); float yaw=pc.cam.x,pitch=pc.cam.y;
    float cy=cos(yaw),sy=sin(yaw),ct=cos(pitch),st=sin(pitch);
    vec3 r=vec3(cy,0.,-sy), up=vec3(sy*st,ct,cy*st), f=vec3(sy*ct,-st,cy*ct);
    float z=pc.cam.z-dot(x,f);float asp=pc.cam.w;
    fixedSun=sunInCamera(yaw,pitch);lookCode=0u;opticalPass=uint(pc.effect.z+.5);
    uv=corners[gl_VertexIndex];
    float size=pc.opts.x*1.25;
    // A sphere occupies its measured volume, with bounded visual overlap between samples.
    if(pc.opts.w>0.5)size=clamp(1.65*pow(max(q.pos.w/(4.1887902*max(q.therm.x,1e-9)),1e-15),1./3.),.18*size,2.2*size);
    shape=vec3(z,size,pc.opts.w);clipDepth=cut?pc.cam.z+pc.effect.w*f.x:-1.;
    // Preserve the horizontal field on a narrow cover screen rather than cropping the impactor.
    float projection=1.85*min(asp,1.);
    vec2 pos=vec2(dot(x,r)/asp,dot(x,up))*projection/max(z,.1);
    vec2 wide=vec2(size/asp,size)*projection/max(z,.1);
    gl_Position=vec4(pos+uv*wide,clamp(z/100.,0.,1.),1.);
    if(z<.15||(cut&&z+size<clipDepth))gl_Position=vec4(3.,3.,1.,1.);
    float t=q.therm.z, iron=q.therm.w;
    float heat=smoothstep(1200.,6500.,t);
    vec3 hot=mix(vec3(.32,.055,.02),vec3(1.,.82,.4),heat);
    vec3 cool=mix(vec3(.115,.15,.18),vec3(.22,.092,.06),iron);
    if(view==5u){color=phaseColor(matterPhase(q.therm));brightness=1.;}
    else if(view==0u){
        Phase ph=matterPhase(q.therm);
        // Pure vapor emits through other vapor, but never occludes opaque matter.
        if((opticalPass==1u&&ph.kind==5)||(opticalPass==2u&&ph.kind!=5)){
            gl_Position=vec4(3.,3.,1.,1.);color=vec3(0);brightness=0.;return;
        }
        lookCode=1u+2u*uint(ph.kind)+uint(iron>.5);
        color=emittedLight(t);
        // Qualitative optical appearance only. Dispersed, low-density gas
        // does not have the same glowing surface as condensed matter.
        float vapor=ph.kind==4?ph.fraction:ph.kind==5?1.:0.;
        color*=mix(1.,sqrt(clamp(q.therm.x/.12,0.,1.)),vapor);
        brightness=1.;
    }
    else if(view==4u){color=mix(cool,hot,smoothstep(1200.,3200.,t));brightness=.35+1.3*heat;}
    else if(view==1u){color=mix(vec3(.10,.58,.86),vec3(.94,.36,.13),iron);brightness=.9;}
    else if(view==2u){color=mix(vec3(.18,.31,.83),vec3(1.,.57,.09),clamp(length(q.vel.xyz)/2.,0.,1.));brightness=1.;}
    else {color=mix(vec3(.11,.45,.72),vec3(1.,.27,.05),smoothstep(2100.,3800.,t));brightness=.9;}
    if(showShock&&q.lastShockTime>=0.&&q.shockHeat>0.&&(pc.effect.y<.5||q.lastShockTime<=pc.effect.x)){
        float age=max(0.,pc.effect.x-q.lastShockTime);
        // About 16 seconds of simulated time; each marker comes from actual
        // dissipative heat, not pre-painted rings or explosion geometry.
        float pulse=clamp(log2(1.+q.shockHeat*1e5)/5.,0.,1.)*exp(-age/.008)*(1.-smoothstep(.018,.022,age));
        if(lookCode!=0u)color+=vec3(.96,.91,1.)*2.5*pulse;
        else {color=mix(color,vec3(.96,.91,1.),.88*pulse);brightness+=2.5*pulse;}
    }
}
