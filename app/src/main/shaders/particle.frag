#version 450
#extension GL_GOOGLE_include_directive : require
#include "matter_look.glsl"
layout(location=0) in vec2 uv;
layout(location=1) in vec3 color;
layout(location=2) in float brightness;
layout(location=3) flat in vec3 shape;
layout(location=4) flat in float clipDepth;
layout(location=5) flat in vec3 fixedSun;
layout(location=6) flat in uint lookCode;
layout(location=7) flat in uint opticalPass;
layout(location=0) out vec4 outColor;
void main(){
    float r2=dot(uv,uv);if(r2>1.)discard;
    vec3 normal=vec3(uv,sqrt(max(1.-r2,0.)));
    float front=shape.x-shape.y*normal.z,back=shape.x+shape.y*normal.z;
    float chord=normal.z;
    if(clipDepth>=0.){
        if(back<clipDepth)discard;
        if(front<clipDepth){chord*=clamp((back-clipDepth)/max(back-front,1e-8),0.,1.);front=clipDepth;normal=vec3(0,0,1);}
    }
    gl_FragDepth=clamp(front/100.,0.,1.);
    if(lookCode!=0u){
        vec3 emission=color;
        // RGB-only additive blend, depth read but not written. Bound each
        // contribution to stay finite even in an extreme 250k overlap.
        if(opticalPass==2u){outColor=vec4(min(emission*chord*.14,vec3(.22)),0);return;}
        // A short chord through a vapor sample contributes less glow. This
        // is a surface-sample proxy, not a volumetric opacity calculation.
        if(phaseFromLook(lookCode)==5u)emission*=.25+.75*normal.z;
        if(shape.z>.5){outColor=vec4(emission,float(lookCode));return;}
        outColor=vec4(displayMatter(shadeMatter(lookCode,emission,normal,fixedSun,vec3(0,0,1))),1.);
        return;
    }
    if(shape.z>.5){outColor=vec4(color,brightness);return;}
    float sun=.25+.75*max(dot(normal,normalize(vec3(-.45,-.65,.65))),0.);
    vec3 v=color*(sun*brightness);
    v=v/(1.+v); // bounded filmic-like display mapping for baseline
    outColor=vec4(pow(max(v,vec3(0)),vec3(1./2.2)),1.);
}
