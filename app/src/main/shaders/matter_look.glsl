// Render-only appearance of actual EOS matter. No added physical particle,
// stored energy, phase transition or simulated heat source is created.
const vec3 worldSunDirection=vec3(-.43,-.57,.70);
vec3 sunInCamera(float yaw,float pitch){
    float cy=cos(yaw),sy=sin(yaw),ct=cos(pitch),st=sin(pitch);
    vec3 r=vec3(cy,0.,-sy),u=vec3(sy*st,ct,cy*st),f=vec3(sy*ct,-st,cy*ct);
    return normalize(vec3(dot(worldSunDirection,r),dot(worldSunDirection,u),dot(worldSunDirection,f)));
}
// Relative visible Planck radiance sampled at red/green/blue wavelengths.
// The exposure and spectral-to-RGB mapping are illustrative, not photometry.
float visibleRadiance(float kelvin,float nm){
    float x=1.4387769e7/(nm*max(kelvin,500.));
    return pow(550./nm,5.)/max(exp(min(x,80.))-1.,1e-12);
}
vec3 emittedLight(float kelvin){
    if(kelvin<=950.||isnan(kelvin)||isinf(kelvin))return vec3(0);
    vec3 spectrum=vec3(visibleRadiance(kelvin,620.),visibleRadiance(kelvin,540.),visibleRadiance(kelvin,460.));
    spectrum/=max(max(spectrum.r,spectrum.g),max(spectrum.b,1e-20));
    float exposure=min(6.,2.5*pow(clamp(kelvin/5000.,0.,4.),4.))*smoothstep(950.,1500.,kelvin);
    return spectrum*exposure;
}
uint phaseFromLook(uint look){return look>0u?(look-1u)/2u:0u;}
bool ironFromLook(uint look){return look>0u&&((look-1u)&1u)!=0u;}
vec3 shadeMatter(uint look,vec3 emission,vec3 normal,vec3 sunlight,vec3 eye){
    uint phase=phaseFromLook(look);bool iron=ironFromLook(look);
    vec3 base=iron?vec3(.145,.12,.105):vec3(.105,.085,.064);
    // The phase changes only visual reflectance/roughness; no strength
    // or opacity is inferred for the hydrodynamic model.
    float roughSpec=.025,gloss=12.;
    if(phase==2u||phase==3u){base*=.55;roughSpec=.14;gloss=48.;}
    else if(phase>=4u){base*=.18;roughSpec=.015;gloss=6.;}
    vec3 halfVector=sunlight+eye;
    halfVector*=inversesqrt(max(dot(halfVector,halfVector),1e-10));
    float daylight=max(dot(normal,sunlight),0.);
    float spec=roughSpec*pow(max(dot(normal,halfVector),0.),gloss)*daylight;
    return emission+base*(.025+1.8*daylight)+vec3(spec);
}
vec3 displayMatter(vec3 v){
    v=max(v,vec3(0));
    v=(v*(2.51*v+.03))/(v*(2.43*v+.59)+.14);
    return pow(clamp(v,0.,1.),vec3(1./2.2));
}
