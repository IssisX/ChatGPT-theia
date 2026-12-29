#include "run_snapshot.h"
#include <zlib.h>
#include <array>
#include <bit>
#include <cstring>
#include <cstdio>
#include <cstdlib>
#include <stdexcept>
#include <system_error>
#include <fcntl.h>
#include <unistd.h>

namespace impact {
namespace {
constexpr uint32_t magic=0x31525554u; // TUR1, little-endian
using Header=std::array<uint32_t,32>;
struct LegacyParticle {V4 pos,vel,therm,home;};
static_assert(sizeof(LegacyParticle)==64);
static_assert(std::endian::native==std::endian::little);
float num(uint32_t v){return std::bit_cast<float>(v);}
uint32_t bits(float v){return std::bit_cast<uint32_t>(v);}
bool within(float x,float lo,float hi){return std::isfinite(x)&&x>=lo&&x<=hi;}
void validate(const SnapshotInfo& i){
    const auto& p=i.params;
    if(p.count<256||p.count>250000||!within(p.angle,0,89)||!within(p.speed,.1,3)||!within(p.massRatio,.01,1)||
       !within(p.core,0,.85)||!within(p.spin,-.6,.6)||!within(i.time,0,1e7)||!within(i.h,1e-4,2)||
       !within(i.contactMph,1,1e6)||!std::isfinite(i.yaw)||!within(i.pitch,-1.45,1.45)||!within(i.zoom,1.8,35)||!within(i.cameraTargetX,-8.,8.)||(i.view&7u)>5u||(i.view&~31u)!=0u)
        throw std::runtime_error("Saved run contains invalid settings");
    for(size_t k=0;k<4;k++)if(!std::isfinite(i.baseline[k])||!std::isfinite(i.diagnostics[k])||!std::isfinite(i.diagnosticMeta[k]))
        throw std::runtime_error("Saved run contains invalid conservation data");
    if(!std::isfinite(i.escapedEnergy)||i.escapedEnergy<0||!std::isfinite(i.escapedCorrection)||i.diagnosticMeta[0]<0||i.diagnosticMeta[1]<0||(i.diagnosticMeta[2]!=0&&i.diagnosticMeta[2]!=1)||
       (i.diagnosticMeta[3]!=0&&i.diagnosticMeta[3]!=1))
        throw std::runtime_error("Saved run contains invalid diagnostic flags");
    if(!within(i.lastContactTime,0,i.time)||!within(i.encounterTime,0,i.lastContactTime)||(i.encounterCount==0&&(i.lastContactTime!=0||i.encounterTime!=0))||(i.encounterCount>0&&i.encounterTime<=0))
        throw std::runtime_error("Saved run contains invalid encounter times");
}
void validateParticles(const SnapshotInfo& i,std::span<const Particle> particles){
    if(particles.size()!=i.params.count)throw std::runtime_error("Saved run particle count mismatch");
    double mass=0,earth=0,core=0;
    for(const auto& p:particles){
        auto lanes=std::bit_cast<std::array<float,16>>(LegacyParticle{p.pos,p.vel,p.therm,p.home});
        if(std::any_of(lanes.begin(),lanes.end(),[](float x){return !std::isfinite(x);})||
           p.pos.w<=0||p.vel.w<0||p.therm.x<=0||p.therm.y<0||p.therm.z<=0||
           !std::isfinite(p.coolingResidual)||p.coolingResidual<0||!within(p.lastShockTime,-1,i.time)||!std::isfinite(p.shockHeat)||p.shockHeat<0||
           (p.therm.w!=0&&p.therm.w!=1)||(p.home.w!=0&&p.home.w!=1))
            throw std::runtime_error("Saved run contains invalid particle state");
        mass+=p.pos.w;if(p.home.w==0)earth+=p.pos.w;if(p.therm.w==1)core+=p.pos.w;
    }
    if(std::abs(mass-(1.+i.params.massRatio))>1e-5||std::abs(earth-1.)>1e-5||
       std::abs(core-mass*i.params.core)>1e-5)throw std::runtime_error("Saved run mass/material mismatch");
}
Header encode(const SnapshotInfo& i){
    const auto& p=i.params;
    Header h{magic,4,p.count,p.seed,bits(p.angle),bits(p.speed),bits(p.massRatio),bits(p.core),bits(p.spin),
        bits(i.time),bits(i.h),bits(i.contactMph)};
    for(size_t k=0;k<4;k++){h[12+k]=bits(i.baseline[k]);h[16+k]=bits(i.diagnostics[k]);h[20+k]=bits(i.diagnosticMeta[k]);}
    h[24]=bits(i.yaw);h[25]=bits(i.pitch);h[26]=bits(i.zoom);h[27]=i.view;h[28]=p.count*sizeof(Particle);h[29]=bits(i.escapedEnergy);h[30]=bits(i.escapedCorrection);h[31]=bits(i.cameraTargetX);
    return h;
}
SnapshotInfo decode(const Header& h){
    if(h[0]!=magic||(h[1]!=1&&h[1]!=2&&h[1]!=3&&h[1]!=4))throw std::runtime_error("Unsupported saved run version");
    if(h[2]>250000||h[28]!=uint64_t(h[2])*(h[1]==1?sizeof(LegacyParticle):sizeof(Particle))||(h[1]==1&&(h[29]||h[30]))||(h[1]<3&&h[31]))throw std::runtime_error("Invalid saved run length");
    SnapshotInfo i;
    i.params={h[2],num(h[4]),num(h[5]),num(h[6]),num(h[7]),h[3],num(h[8])};
    i.time=num(h[9]);i.h=num(h[10]);i.contactMph=num(h[11]);
    for(size_t k=0;k<4;k++){i.baseline[k]=num(h[12+k]);i.diagnostics[k]=num(h[16+k]);i.diagnosticMeta[k]=num(h[20+k]);}
    i.yaw=num(h[24]);i.pitch=num(h[25]);i.zoom=num(h[26]);i.view=h[27];if(h[1]>=2){i.escapedEnergy=num(h[29]);i.escapedCorrection=num(h[30]);}if(h[1]>=3)i.cameraTargetX=num(h[31]);validate(i);return i;
}
struct Gzip {
    gzFile file;
    explicit Gzip(const std::filesystem::path& p,const char* mode):file(gzopen(p.c_str(),mode)){
        if(!file)throw std::runtime_error("Cannot open saved run");
    }
    ~Gzip(){if(file)gzclose(file);}
    void close(){if(file){auto f=file;file=nullptr;if(gzclose(f)!=Z_OK)throw std::runtime_error("Saved run compression failed");}}
    void write(const void* p,size_t n){if(gzwrite(file,p,unsigned(n))!=int(n))throw std::runtime_error("Saved run write failed");}
    void read(void* p,size_t n){
        auto* bytes=static_cast<char*>(p);
        while(n){int got=gzread(file,bytes,unsigned(n));if(got<=0)throw std::runtime_error("Truncated or corrupt saved run");bytes+=got;n-=size_t(got);}
    }
};
void syncFile(const std::filesystem::path& p){
    const int fd=open(p.c_str(),O_RDONLY|O_CLOEXEC);
    if(fd<0)throw std::runtime_error("Cannot flush saved run");
    const int rc=fsync(fd);close(fd);
    if(rc!=0)throw std::runtime_error("Cannot flush saved run");
}
}
void saveSnapshot(const std::filesystem::path& path,const SnapshotInfo& info,std::span<const Particle> particles){
    validate(info);validateParticles(info,particles);
    const Header h=encode(info);
    // mkstemp gives this write a private, unique temporary name. Old saved
    // runs remain untouched until the completed compressed file is flushed.
    std::string tmp=path.string()+".tmp-XXXXXX";
    int fd=mkstemp(tmp.data());if(fd<0)throw std::runtime_error("Cannot create saved run");
    close(fd);
    const std::filesystem::path partial(tmp);
    try{
        Gzip f(partial,"wb1");f.write(h.data(),sizeof(h));const std::array<uint32_t,3> extra{bits(info.lastContactTime),bits(info.encounterTime),info.encounterCount};f.write(extra.data(),sizeof(extra));f.write(particles.data(),particles.size_bytes());f.close();
        syncFile(partial);
        if(std::rename(partial.c_str(),path.c_str())!=0)throw std::runtime_error("Cannot finish saved run");
        // A directory sync is best effort: the completed file has already
        // been atomically installed and the old one was never half-written.
        auto parent=path.parent_path();int dir=open(parent.empty()?".":parent.c_str(),O_RDONLY|O_DIRECTORY|O_CLOEXEC);
        if(dir>=0){fsync(dir);close(dir);}
    }catch(...){std::error_code ec;std::filesystem::remove(partial,ec);throw;}
}
SavedSnapshot loadSnapshot(const std::filesystem::path& path){
    Gzip f(path,"rb");Header h{};f.read(h.data(),sizeof(h));
    SavedSnapshot out;out.info=decode(h);
    if(h[1]>=4){std::array<uint32_t,3> extra{};f.read(extra.data(),sizeof(extra));out.info.lastContactTime=num(extra[0]);out.info.encounterTime=num(extra[1]);out.info.encounterCount=extra[2];validate(out.info);}
    out.particles.resize(out.info.params.count);
    if(h[1]==1){
        std::vector<LegacyParticle> old(out.particles.size());f.read(old.data(),old.size()*sizeof(LegacyParticle));
        for(size_t k=0;k<old.size();++k)out.particles[k]={old[k].pos,old[k].vel,old[k].therm,old[k].home};
    }else f.read(out.particles.data(),out.particles.size()*sizeof(Particle));
    char extra;
    if(gzread(f.file,&extra,1)!=0||!gzeof(f.file))throw std::runtime_error("Unexpected or corrupt saved run data");
    f.close();validateParticles(out.info,out.particles);return out;
}
}
