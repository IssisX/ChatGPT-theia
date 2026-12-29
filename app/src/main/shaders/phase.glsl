// Equilibrium estimates derived from the original model's coexistence curves.
// Temperature and density are the simulated EOS state, not screen position.
#include "phase_curves.glsl"
// 0 unknown, 1 solid, 2 melting, 3 liquid, 4 condensed-vapor mix,
// 5 vapor/gas, 6 supercritical fluid. The mixture fraction is by mass.
struct Phase {int kind;float fraction;};
vec2 phaseBound(int start,int count,float temp,bool vapor){
    int lo=start,hi=start+count-1;
    while(hi-lo>1){int mid=(lo+hi)/2;if(phaseRows[mid].x<=temp)lo=mid;else hi=mid;}
    vec3 a=phaseRows[lo],b=phaseRows[hi];
    float f=clamp((temp-a.x)/(b.x-a.x),0.,1.);
    vec2 outBounds=mix(a.yz,b.yz,f);
    // Vapor density spans many orders of magnitude with temperature.
    if(vapor)outBounds.x=exp(mix(log(a.y),log(b.y),f));
    return outBounds;
}
// Specific volume is additive in a two-phase equilibrium (lever rule).
float phaseMass(float rho,vec2 boundary){
    float ratio=boundary.x/boundary.y;
    return clamp((boundary.x/rho-ratio)/max(1.-ratio,1e-7),0.,1.);
}
Phase matterPhase(vec4 q){
    if(any(isnan(q))||any(isinf(q))||q.x<=0.||q.y<0.||q.z<=0.||q.w<0.||q.w>1.)return Phase(0,0.);
    int mat=int(q.w+.5);ivec4 offsets=phaseOffsets[mat];vec3 cp=phaseCritical[mat];
    float rho=q.x,temp=q.z;
    // The narrow high-pressure melt interval is evaluated before the fluid
    // critical region; a hot, highly compressed crystal need not be vapor.
    if(temp<cp.z){
        if(rho>=phaseRows[offsets.z].z)return Phase(1,0.);
    }else if(temp<=phaseRows[offsets.z+offsets.w-1].x){
        vec2 melt=phaseBound(offsets.z,offsets.w,temp,false);
        if(rho>=melt.y)return Phase(1,0.);
        if(rho>melt.x&&melt.x<melt.y)return Phase(2,phaseMass(rho,melt));
    }else return Phase(0,0.); // outside the measured model curve
    if(temp<phaseRows[offsets.x].x)return Phase(0,0.);
    if(temp<cp.x){
        vec2 vapor=phaseBound(offsets.x,offsets.y,temp,true);
        if(rho<=vapor.x)return Phase(5,1.);
        if(rho<vapor.y&&vapor.x<vapor.y)return Phase(4,phaseMass(rho,vapor));
        return Phase(temp>=cp.z?3:1,0.);
    }
    return Phase(q.y>=cp.y?6:5,0.);
}
vec3 phaseColor(Phase p){
    if(p.kind==1)return vec3(.22,.42,.74);
    if(p.kind==2)return vec3(.98,.72,.18);
    if(p.kind==3)return vec3(.95,.29,.06);
    if(p.kind==4)return mix(vec3(.80,.24,.76),vec3(.38,.24,.90),p.fraction);
    if(p.kind==5)return vec3(.08,.8,.87);
    if(p.kind==6)return vec3(.95,.94,.74);
    return vec3(.42);
}
