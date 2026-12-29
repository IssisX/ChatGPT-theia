#version 450
struct Segment {vec4 a,b;};
layout(std430,set=0,binding=0) readonly buffer Lines {Segment line[];};
layout(push_constant) uniform Push {vec4 cam;vec4 opts;} pc;
layout(location=0) flat out vec3 color;
const vec2 C[6]=vec2[6](vec2(0,-1),vec2(1,-1),vec2(0,1),vec2(0,1),vec2(1,-1),vec2(1,1));
void main(){
    Segment e=line[gl_InstanceIndex];
    e.a.x-=pc.opts.z;e.b.x-=pc.opts.z;
    float cy=cos(pc.cam.x),sy=sin(pc.cam.x),ct=cos(pc.cam.y),st=sin(pc.cam.y);
    vec3 right=vec3(cy,0,-sy),up=vec3(sy*st,ct,cy*st),forward=vec3(sy*ct,-st,cy*ct);
    float za=pc.cam.z-dot(e.a.xyz,forward),zb=pc.cam.z-dot(e.b.xyz,forward);
    color=e.a.w>1.5?vec3(.97,.64,.24):e.a.w>.5?vec3(.28,.40,.46):vec3(.28,.76,.84);
    if(max(za,zb)<.15){gl_Position=vec4(3,3,0,1);return;}
    vec3 a=e.a.xyz,b=e.b.xyz;
    if(za<.15){a=mix(a,b,(.15-za)/(zb-za));za=.15;}
    if(zb<.15){b=mix(b,a,(.15-zb)/(za-zb));zb=.15;}
    float scale=1.85*min(pc.cam.w,1.);
    vec2 pa=vec2(dot(a,right)/pc.cam.w,dot(a,up))*scale/za;
    vec2 pb=vec2(dot(b,right)/pc.cam.w,dot(b,up))*scale/zb;
    vec2 size=pc.opts.xy,dir=(pb-pa)*size*.5;
    float len=length(dir);
    if(len<.05){gl_Position=vec4(3,3,0,1);return;}
    vec2 side=vec2(-dir.y,dir.x)/len*2./size*(e.a.w>1.5?1.4:.95);
    vec2 v=C[gl_VertexIndex];
    gl_Position=vec4(mix(pa,pb,v.x)+side*v.y,0,1);
}
