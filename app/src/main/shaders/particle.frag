#version 450
layout(location=0) in vec2 uv;
layout(location=1) in vec3 color;
layout(location=2) in float brightness;
layout(location=0) out vec4 outColor;
void main(){
    float r2=dot(uv,uv);if(r2>1.)discard;
    vec3 normal=vec3(uv,sqrt(max(1.-r2,0.)));
    float sun=.25+.75*max(dot(normal,normalize(vec3(-.45,-.65,.65))),0.);
    vec3 v=color*(sun*brightness);
    v=v/(1.+v); // bounded filmic-like display mapping for baseline
    outColor=vec4(pow(max(v,vec3(0)),vec3(1./2.2)),1.);
}
