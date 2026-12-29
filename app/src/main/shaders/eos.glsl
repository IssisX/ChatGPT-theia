// ANEOS v1 layout matches eos.h and tools/pack_eos.py.
// The includer supplies an immutable uint eosWords[] storage buffer.
// Metadata remains integers; only numeric table values are bit-cast.
struct EosSample {float u;float pressure;float sound;float temperature;bool valid;};
struct EosGrid {uint nr;uint nt;uint r;uint t;uint v;};
EosGrid eosGrid(uint material){
    uint i=4u+6u*material;
    return EosGrid(eosWords[i],eosWords[i+1u],eosWords[i+2u],eosWords[i+3u],eosWords[i+4u]);
}
float eosVal(uint at){return uintBitsToFloat(eosWords[at]);}
float eosFrac(float x,float lo,float hi){return clamp((x-lo)/(hi-lo),0.,1.);}
float eosMix(float a,float b,float f){precise float result=a*(1.-f)+b*f;return result;}
bool eosFinite(float x){return !isnan(x)&&!isinf(x);}
uint eosCell(uint offset,uint n,float x){
    uint lo=0u,hi=n-1u;
    while(hi-lo>1u){uint mid=lo+(hi-lo)/2u;if(eosVal(offset+mid)<=x)lo=mid;else hi=mid;}
    return lo;
}
float eosColumn(EosGrid g,uint r,uint t,uint component,float f){
    uint at=g.v+3u*(t*g.nr+r)+component;
    return eosMix(eosVal(at),eosVal(at+3u),f);
}
EosSample eosSample(EosGrid g,uint r,uint t,float x,float y,bool valid){
    return EosSample(eosMix(eosColumn(g,r,t,0u,x),eosColumn(g,r,t+1u,0u,x),y),
                     eosMix(eosColumn(g,r,t,1u,x),eosColumn(g,r,t+1u,1u,x),y),
                     eosMix(eosColumn(g,r,t,2u,x),eosColumn(g,r,t+1u,2u,x),y),
                     eosMix(eosVal(g.t+t),eosVal(g.t+t+1u),y),valid);
}
EosSample eosRhoTemperature(uint material,float rho,float temp){
    if(material>1u||!eosFinite(rho)||!eosFinite(temp)||rho<=0.||temp<=0.)return EosSample(0.,0.,0.,0.,false);
    EosGrid g=eosGrid(material);
    bool ok=rho>=eosVal(g.r)&&rho<=eosVal(g.r+g.nr-1u)&&temp>=eosVal(g.t)&&temp<=eosVal(g.t+g.nt-1u);
    uint ri=eosCell(g.r,g.nr,rho),ti=eosCell(g.t,g.nt,temp);
    return eosSample(g,ri,ti,eosFrac(rho,eosVal(g.r+ri),eosVal(g.r+ri+1u)),
        eosFrac(temp,eosVal(g.t+ti),eosVal(g.t+ti+1u)),ok);
}
EosSample eosRhoEnergy(uint material,float rho,float u){
    if(material>1u||!eosFinite(rho)||!eosFinite(u)||rho<=0.||u<0.)return EosSample(0.,0.,0.,0.,false);
    EosGrid g=eosGrid(material);
    uint ri=eosCell(g.r,g.nr,rho);
    float x=eosFrac(rho,eosVal(g.r+ri),eosVal(g.r+ri+1u));
    float emin=eosColumn(g,ri,0u,0u,x),emax=eosColumn(g,ri,g.nt-1u,0u,x);
    // The host and shader may round a boundary expression differently by
    // one ULP. Clamp only that machine-rounding discrepancy, not a physical
    // out-of-domain state.
    float tol=4.*1.1920929e-7*max(abs(u),1e-30);
    bool ok=rho>=eosVal(g.r)&&rho<=eosVal(g.r+g.nr-1u)&&u>=emin-tol&&u<=emax+tol;
    uint lo=0u,hi=g.nt-1u;
    float query=clamp(u,emin,emax);
    while(hi-lo>1u){uint mid=lo+(hi-lo)/2u;if(eosColumn(g,ri,mid,0u,x)<=query)lo=mid;else hi=mid;}
    float a=eosColumn(g,ri,lo,0u,x),b=eosColumn(g,ri,hi,0u,x);
    // Flat temperature-energy segments are non-invertible; choose upper end.
    return eosSample(g,ri,lo,x,b>a?eosFrac(query,a,b):1.,ok);
}

// ANEOS pressure is nondecreasing on every temperature row of the pinned
// iron/forsterite tables; interpolation in T preserves that ordering.
// At a coexistence plateau density is nonunique: keep the closest density
// to the uncorrected estimate instead of inventing a different phase.
float eosPressureAt(EosGrid g,uint r,uint t,float y){
    uint at=g.v+3u*(t*g.nr+r)+1u;
    return eosMix(eosVal(at),eosVal(at+3u*g.nr),y);
}
bool eosTemperaturePressureDensity(uint material,float temp,float pressure,float reference,out float rho){
    rho=reference;
    if(material>1u||!eosFinite(temp)||!eosFinite(pressure)||!eosFinite(reference)||reference<=0.)return false;
    EosGrid g=eosGrid(material);
    if(temp<eosVal(g.t)||temp>eosVal(g.t+g.nt-1u))return false;
    uint ti=eosCell(g.t,g.nt,temp);
    float y=eosFrac(temp,eosVal(g.t+ti),eosVal(g.t+ti+1u));
    float p0=eosPressureAt(g,0u,ti,y),p1=eosPressureAt(g,g.nr-1u,ti,y);
    if(pressure<p0||pressure>p1)return false;
    uint lo=0u,hi=g.nr-1u;
    while(lo<hi){uint mid=lo+(hi-lo)/2u;if(eosPressureAt(g,mid,ti,y)<pressure)lo=mid+1u;else hi=mid;}
    uint first=lo;
    float upper=eosPressureAt(g,first,ti,y);
    if(upper==pressure){
        lo=first;hi=g.nr-1u;
        while(lo<hi){uint mid=lo+(hi-lo+1u)/2u;if(eosPressureAt(g,mid,ti,y)>pressure)hi=mid-1u;else lo=mid;}
        rho=clamp(reference,eosVal(g.r+first),eosVal(g.r+lo));
    }else{
        if(first==0u)return false;
        float lower=eosPressureAt(g,first-1u,ti,y);
        if(upper<=lower)return false;
        rho=eosMix(eosVal(g.r+first-1u),eosVal(g.r+first),eosFrac(pressure,lower,upper));
    }
    return eosFinite(rho)&&rho>0.;
}
