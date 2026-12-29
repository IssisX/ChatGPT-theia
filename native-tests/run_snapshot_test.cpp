#include "run_snapshot.h"
#include "planet_profile.h"
#include <fstream>
#include <iostream>
#include <cassert>
#include <cstring>
#include <unistd.h>
#include <zlib.h>
using namespace impact;
int main(int argc,char**argv){
    assert(argc==2);std::ifstream f(argv[1],std::ios::binary|std::ios::ate);assert(f);auto bytes=f.tellg();std::vector<uint32_t> data(size_t(bytes)/4);f.seekg(0);f.read(reinterpret_cast<char*>(data.data()),bytes);assert(f);
    EosTable eos(data);SnapshotInfo s;s.params.count=250000;s.params.seed=0xfedcba98u;s.time=1.25f;
    s.h=.033f;s.contactMph=21100;s.yaw=.45f;s.pitch=-.3f;s.zoom=8.1f;s.view=2;
    s.baseline[0]=-.584f;s.baseline[1]=.02f;s.baseline[2]=.03f;s.baseline[3]=.04f;
    s.diagnostics[0]=-.583f;s.diagnostics[1]=.021f;s.diagnostics[2]=.031f;s.diagnostics[3]=.039f;
    s.escapedEnergy=.001f;s.escapedCorrection=1e-11f;
    s.diagnosticMeta[0]=1.2f;s.diagnosticMeta[1]=.09f;s.diagnosticMeta[2]=s.diagnosticMeta[3]=1;
    auto p=profileScene(s.params,eos,hydrostaticPlanet(eos,1,s.params.core),hydrostaticPlanet(eos,s.params.massRatio,s.params.core)).particles;
    const auto dir=std::filesystem::temp_directory_path()/("theia-snapshot-test-"+std::to_string(getpid()));
    std::filesystem::create_directories(dir);s.cameraTargetX=.654f;s.lastContactTime=1.1f;s.encounterTime=.85f;s.encounterCount=2;auto file=dir/"run.theia";
    saveSnapshot(file,s,p);auto loaded=loadSnapshot(file);
    assert(loaded.particles.size()==p.size()&&std::memcmp(p.data(),loaded.particles.data(),p.size()*sizeof(Particle))==0);
    assert(loaded.info.params.seed==s.params.seed&&loaded.info.params.massRatio==s.params.massRatio&&loaded.info.time==s.time&&loaded.info.view==s.view&&loaded.info.zoom==s.zoom);
    assert(std::memcmp(s.baseline,loaded.info.baseline,16)==0&&std::memcmp(s.diagnostics,loaded.info.diagnostics,16)==0&&std::memcmp(s.diagnosticMeta,loaded.info.diagnosticMeta,16)==0);
    assert(loaded.info.escapedEnergy==s.escapedEnergy&&loaded.info.escapedCorrection==s.escapedCorrection&&loaded.info.cameraTargetX==s.cameraTargetX&&loaded.info.lastContactTime==s.lastContactTime&&loaded.info.encounterTime==s.encounterTime&&loaded.info.encounterCount==2);
    auto size=std::filesystem::file_size(file);
    // Write an exact version-1 fixture from the four old vec4 fields.
    auto legacy=dir/"legacy.theia";std::array<uint32_t,32> header{};
    {gzFile z=gzopen(file.c_str(),"rb");assert(gzread(z,header.data(),sizeof(header))==sizeof(header));assert(gzclose(z)==Z_OK);}
    auto legacy3=header;legacy3[1]=3;
    auto v3=dir/"legacy3.theia";{gzFile z=gzopen(v3.c_str(),"wb1");assert(gzwrite(z,legacy3.data(),sizeof(legacy3))==sizeof(legacy3));assert(gzwrite(z,p.data(),p.size()*sizeof(Particle))==int(p.size()*sizeof(Particle)));assert(gzclose(z)==Z_OK);}
    auto reopened3=loadSnapshot(v3);assert(reopened3.info.cameraTargetX==s.cameraTargetX&&reopened3.info.encounterCount==0&&reopened3.info.lastContactTime==0&&std::memcmp(reopened3.particles.data(),p.data(),p.size()*sizeof(Particle))==0);
    auto legacy2=header;legacy2[1]=2;legacy2[31]=0;
    auto v2=dir/"legacy2.theia";{gzFile z=gzopen(v2.c_str(),"wb1");assert(gzwrite(z,legacy2.data(),sizeof(legacy2))==sizeof(legacy2));assert(gzwrite(z,p.data(),p.size()*sizeof(Particle))==int(p.size()*sizeof(Particle)));assert(gzclose(z)==Z_OK);}
    auto reopened2=loadSnapshot(v2);assert(reopened2.info.cameraTargetX==0&&reopened2.info.escapedEnergy==s.escapedEnergy&&std::memcmp(reopened2.particles.data(),p.data(),p.size()*sizeof(Particle))==0);
    header[1]=1;header[28]=s.params.count*64;header[29]=header[30]=header[31]=0;
    {gzFile z=gzopen(legacy.c_str(),"wb1");assert(gzwrite(z,header.data(),sizeof(header))==sizeof(header));
        for(const auto& particle:p)assert(gzwrite(z,&particle.pos,64)==64);assert(gzclose(z)==Z_OK);}
    auto migrated=loadSnapshot(legacy);assert(migrated.info.escapedEnergy==0&&migrated.info.escapedCorrection==0&&migrated.info.cameraTargetX==0);
    assert(std::memcmp(migrated.particles.data(),p.data(),p.size()*sizeof(Particle))==0);
    auto rawFile=dir/"raw.theia";auto rawInfo=s;rawInfo.view=4;saveSnapshot(rawFile,rawInfo,p);assert(loadSnapshot(rawFile).info.view==4);rawInfo.view=5;saveSnapshot(rawFile,rawInfo,p);assert(loadSnapshot(rawFile).info.view==5);rawInfo.view=29;saveSnapshot(rawFile,rawInfo,p);assert(loadSnapshot(rawFile).info.view==29);
    std::cout<<"250,000-particle exact snapshot: "<<size<<" bytes compressed from "<<p.size()*sizeof(Particle)<<'\n';
    // A failed replacement must leave the existing valid run readable.
    p[0].pos.x=NAN;bool bad=false;try{saveSnapshot(file,s,p);}catch(const std::exception&){bad=true;}assert(bad);
    auto still=loadSnapshot(file);assert(still.particles[0].pos.x==loaded.particles[0].pos.x);
    auto truncated=dir/"truncated.theia";std::filesystem::copy_file(file,truncated);std::filesystem::resize_file(truncated,size-35);
    bad=false;try{(void)loadSnapshot(truncated);}catch(const std::exception&){bad=true;}assert(bad);
    auto corrupt=dir/"corrupt.theia";std::filesystem::copy_file(file,corrupt);{std::fstream z(corrupt,std::ios::in|std::ios::out|std::ios::binary);z.seekg(size/2);char c;z.get(c);z.seekp(size/2);z.put(c^0x10);}
    bad=false;try{(void)loadSnapshot(corrupt);}catch(const std::exception&){bad=true;}assert(bad);
    auto newer=dir/"newer.theia";{gzFile z=gzopen(newer.c_str(),"wb");std::array<uint32_t,32> header{0x31525554u,5};assert(gzwrite(z,header.data(),sizeof(header))==sizeof(header));assert(gzclose(z)==Z_OK);}
    bad=false;try{(void)loadSnapshot(newer);}catch(const std::exception&){bad=true;}assert(bad);
    std::filesystem::remove_all(dir);std::cout<<"PASS exact saved run, camera and diagnostic metadata, corrupt/truncated refusal, existing run preserved\n";
}
