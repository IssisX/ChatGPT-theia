// Headless execution of the scalable GPU spatial pipeline.
// Software Vulkan validation is not a substitute for Adreno device testing.
#include <vulkan/vulkan.h>
#include "physics.h"
#include "spatial_schedule.h"
#include "gpu_timing.h"
#include "planet_profile.h"
#include "run_snapshot.h"
#include <unistd.h>
#include <array>
#include <bit>
#include <cassert>
#include <cstring>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <vector>
#include <atomic>
#include <limits>
#include <chrono>
#include <numeric>
#include <iomanip>

static std::atomic<int> errors{0};
static VKAPI_ATTR VkBool32 VKAPI_CALL report(VkDebugUtilsMessageSeverityFlagBitsEXT s,
    VkDebugUtilsMessageTypeFlagsEXT, const VkDebugUtilsMessengerCallbackDataEXT* d, void*) {
    if (s & VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT) ++errors;
    std::cerr << d->pMessage << '\n'; return VK_FALSE;
}
static void check(VkResult r){if(r!=VK_SUCCESS)throw std::runtime_error("Vulkan result "+std::to_string(r));}
using Push=impact::SpatialPush;
struct Buf {VkBuffer buffer{};VkDeviceMemory memory{};void* data{};};
int main(int argc,char** argv){
    if(argc!=3&&argc!=4) return 2;
    const bool encounters=argc==4&&std::string(argv[3])=="encounters";
    const bool parity=argc==4&&std::string(argv[3])=="parity";
    const bool continuity=argc==4&&std::string(argv[3])=="continuity";
    const bool impactPicture=argc==4&&std::string(argv[3])=="impact-picture";
    const bool impactRun=impactPicture||(argc==4&&std::string(argv[3])=="impact");
    const bool settling=argc==4&&std::string(argv[3])=="settling";
    const bool interfaces=argc==4&&std::string(argv[3])=="interfaces";
    const bool shock=argc==4&&std::string(argv[3])=="shock";
    const bool cooling=argc==4&&std::string(argv[3])=="cooling";
    const bool prefix=argc==4&&std::string(argv[3])=="prefix";
    const char* layers[]={"VK_LAYER_KHRONOS_validation"};
    const char* extensions[]={VK_EXT_DEBUG_UTILS_EXTENSION_NAME,VK_EXT_VALIDATION_FEATURES_EXTENSION_NAME};
    VkValidationFeatureEnableEXT enabled[]={VK_VALIDATION_FEATURE_ENABLE_SYNCHRONIZATION_VALIDATION_EXT};
    VkValidationFeaturesEXT vf{VK_STRUCTURE_TYPE_VALIDATION_FEATURES_EXT};vf.enabledValidationFeatureCount=1;vf.pEnabledValidationFeatures=enabled;
    VkDebugUtilsMessengerCreateInfoEXT di{VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT};
    di.messageSeverity=VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;di.messageType=VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT|VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT;di.pfnUserCallback=report;
    vf.pNext=&di;
    VkApplicationInfo ai{VK_STRUCTURE_TYPE_APPLICATION_INFO};ai.apiVersion=VK_API_VERSION_1_3;
    VkInstanceCreateInfo ic{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};ic.pNext=&vf;ic.pApplicationInfo=&ai;ic.enabledLayerCount=1;ic.ppEnabledLayerNames=layers;ic.enabledExtensionCount=2;ic.ppEnabledExtensionNames=extensions;
    VkInstance instance{};check(vkCreateInstance(&ic,nullptr,&instance));
    auto createDebug=reinterpret_cast<PFN_vkCreateDebugUtilsMessengerEXT>(vkGetInstanceProcAddr(instance,"vkCreateDebugUtilsMessengerEXT"));
    auto destroyDebug=reinterpret_cast<PFN_vkDestroyDebugUtilsMessengerEXT>(vkGetInstanceProcAddr(instance,"vkDestroyDebugUtilsMessengerEXT"));
    VkDebugUtilsMessengerEXT messenger{};check(createDebug(instance,&di,nullptr,&messenger));
    uint32_t n=0;check(vkEnumeratePhysicalDevices(instance,&n,nullptr));assert(n);
    std::vector<VkPhysicalDevice> devices(n);check(vkEnumeratePhysicalDevices(instance,&n,devices.data()));
    VkPhysicalDevice physical{};uint32_t family=0;
    for(auto d:devices){
        VkPhysicalDeviceProperties props{};vkGetPhysicalDeviceProperties(d,&props);if(props.apiVersion<VK_API_VERSION_1_3)continue;
        VkPhysicalDeviceVulkan13Features f{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};VkPhysicalDeviceFeatures2 f2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};f2.pNext=&f;vkGetPhysicalDeviceFeatures2(d,&f2);if(!f.synchronization2)continue;
        uint32_t qn=0;vkGetPhysicalDeviceQueueFamilyProperties(d,&qn,nullptr);std::vector<VkQueueFamilyProperties> qp(qn);vkGetPhysicalDeviceQueueFamilyProperties(d,&qn,qp.data());
        for(uint32_t i=0;i<qn;i++)if(qp[i].queueFlags&VK_QUEUE_COMPUTE_BIT){physical=d;family=i;break;}
        if(physical)break;
    }
    assert(physical);VkPhysicalDeviceProperties prop{};vkGetPhysicalDeviceProperties(physical,&prop);std::cout<<prop.deviceName<<'\n';
    float priority=1;VkDeviceQueueCreateInfo qi{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};qi.queueFamilyIndex=family;qi.queueCount=1;qi.pQueuePriorities=&priority;
    VkPhysicalDeviceVulkan13Features f{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};f.synchronization2=VK_TRUE;
    VkDeviceCreateInfo dc{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};dc.pNext=&f;dc.queueCreateInfoCount=1;dc.pQueueCreateInfos=&qi;
    VkDevice device{};check(vkCreateDevice(physical,&dc,nullptr,&device));VkQueue queue{};vkGetDeviceQueue(device,family,0,&queue);
    VkPhysicalDeviceMemoryProperties mp{};vkGetPhysicalDeviceMemoryProperties(physical,&mp);
    auto buffer=[&](VkDeviceSize size){
        Buf b;VkBufferCreateInfo bi{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};bi.size=size;bi.usage=VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;bi.sharingMode=VK_SHARING_MODE_EXCLUSIVE;
        check(vkCreateBuffer(device,&bi,nullptr,&b.buffer));VkMemoryRequirements req{};vkGetBufferMemoryRequirements(device,b.buffer,&req);
        uint32_t mt=0;for(;mt<mp.memoryTypeCount;mt++)if((req.memoryTypeBits&(1u<<mt))&&(mp.memoryTypes[mt].propertyFlags&6)==6)break;
        assert(mt<mp.memoryTypeCount);VkMemoryAllocateInfo ma{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};ma.allocationSize=req.size;ma.memoryTypeIndex=mt;
        check(vkAllocateMemory(device,&ma,nullptr,&b.memory));check(vkBindBufferMemory(device,b.buffer,b.memory,0));check(vkMapMemory(device,b.memory,0,size,0,&b.data));return b;
    };
    constexpr uint32_t capacity=250000,cells=262144,nodes=299593,maxGroups=(capacity+63)/64;
    std::ifstream eosFile(argv[2],std::ios::binary|std::ios::ate);assert(eosFile);auto eosBytes=eosFile.tellg();assert(eosBytes>0&&eosBytes%4==0);
    std::vector<uint32_t> material(size_t(eosBytes)/4);eosFile.seekg(0);eosFile.read(reinterpret_cast<char*>(material.data()),eosBytes);assert(eosFile);
    impact::EosTable eos(material);
    constexpr uint32_t bindingCount=impact::spatialBindingCount;
    assert(prop.limits.maxPerStageDescriptorStorageBuffers>=bindingCount);
    assert(prop.limits.maxComputeWorkGroupCount[0]>=4096);
    assert(prop.limits.maxStorageBufferRange>=std::max<uint64_t>(capacity*sizeof(impact::Particle),uint64_t(eosBytes)));
    std::array<Buf,bindingCount> buffers{
        buffer(capacity*sizeof(impact::Particle)),buffer(capacity*8),buffer(capacity*8),
        buffer(maxGroups*16*4),buffer(cells*8),buffer(nodes*16),buffer(sizeof(impact::SpatialState)),buffer(capacity*16),buffer(capacity*sizeof(impact::Particle)),
        buffer(eosBytes),buffer(capacity*16)};
    std::memcpy(buffers[9].data,material.data(),size_t(eosBytes));
    VkDescriptorSetLayoutBinding bindings[bindingCount]{};
    for(uint32_t i=0;i<bindingCount;i++)bindings[i]={i,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,1,VK_SHADER_STAGE_COMPUTE_BIT,nullptr};
    VkDescriptorSetLayoutCreateInfo sl{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};sl.bindingCount=bindingCount;sl.pBindings=bindings;VkDescriptorSetLayout setLayout{};check(vkCreateDescriptorSetLayout(device,&sl,nullptr,&setLayout));
    VkDescriptorPoolSize ps{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,bindingCount};VkDescriptorPoolCreateInfo pd{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};pd.maxSets=1;pd.poolSizeCount=1;pd.pPoolSizes=&ps;VkDescriptorPool pool{};check(vkCreateDescriptorPool(device,&pd,nullptr,&pool));
    VkDescriptorSetAllocateInfo sa{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};sa.descriptorPool=pool;sa.descriptorSetCount=1;sa.pSetLayouts=&setLayout;VkDescriptorSet set{};check(vkAllocateDescriptorSets(device,&sa,&set));
    VkDescriptorBufferInfo infos[bindingCount]{};VkWriteDescriptorSet w[bindingCount]{};
    for(uint32_t i=0;i<bindingCount;i++){infos[i]={buffers[i].buffer,0,VK_WHOLE_SIZE};w[i].sType=VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;w[i].dstSet=set;w[i].dstBinding=i;w[i].descriptorCount=1;w[i].descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;w[i].pBufferInfo=&infos[i];}
    vkUpdateDescriptorSets(device,bindingCount,w,0,nullptr);
    VkPushConstantRange pc{VK_SHADER_STAGE_COMPUTE_BIT,0,sizeof(Push)};VkPipelineLayoutCreateInfo li{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};li.setLayoutCount=1;li.pSetLayouts=&setLayout;li.pushConstantRangeCount=1;li.pPushConstantRanges=&pc;VkPipelineLayout layout{};check(vkCreatePipelineLayout(device,&li,nullptr,&layout));
    std::ifstream in(argv[1],std::ios::binary|std::ios::ate);assert(in);auto bytes=in.tellg();assert(bytes>0&&bytes%4==0);std::vector<uint32_t> spv(size_t(bytes)/4);in.seekg(0);in.read(reinterpret_cast<char*>(spv.data()),bytes);assert(in);
    VkShaderModuleCreateInfo sm{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};sm.codeSize=size_t(bytes);sm.pCode=spv.data();VkShaderModule shader{};check(vkCreateShaderModule(device,&sm,nullptr,&shader));
    VkComputePipelineCreateInfo cp{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};cp.layout=layout;cp.stage={VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,nullptr,0,VK_SHADER_STAGE_COMPUTE_BIT,shader,"main",nullptr};VkPipeline pipeline{};check(vkCreateComputePipelines(device,VK_NULL_HANDLE,1,&cp,nullptr,&pipeline));
    VkCommandPoolCreateInfo ci{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};ci.queueFamilyIndex=family;ci.flags=VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;VkCommandPool cmdpool{};check(vkCreateCommandPool(device,&ci,nullptr,&cmdpool));
    VkCommandBufferAllocateInfo ca{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};ca.commandPool=cmdpool;ca.level=VK_COMMAND_BUFFER_LEVEL_PRIMARY;ca.commandBufferCount=1;VkCommandBuffer cmd{};check(vkAllocateCommandBuffers(device,&ca,&cmd));
    auto barrier=[&](VkPipelineStageFlags2 src,VkAccessFlags2 a,VkPipelineStageFlags2 dst,VkAccessFlags2 b){VkMemoryBarrier2 m{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};m.srcStageMask=src;m.srcAccessMask=a;m.dstStageMask=dst;m.dstAccessMask=b;VkDependencyInfo dep{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};dep.memoryBarrierCount=1;dep.pMemoryBarriers=&m;vkCmdPipelineBarrier2(cmd,&dep);};
    constexpr float theta=.4f,soft=.02f;
    struct Pair {uint32_t code,index;};
    using Global=impact::SpatialState;
    auto run=[&](const std::vector<impact::Particle>& scene,float h,bool bad=false,bool integrate=false,bool reject=false,bool keepState=false,bool radiate=false){
        uint32_t count=uint32_t(scene.size()),groups=(count+63)/64;
        std::memcpy(buffers[0].data,scene.data(),count*sizeof(scene[0]));
        // Deliberately dirty all reused buffers. A stage may not rely on
        // their initially being zeroed by a driver.
        std::memset(buffers[1].data,0xA5,count*8);std::memset(buffers[2].data,0xA5,count*8);
        std::memset(buffers[3].data,0xA5,groups*16*4);std::memset(buffers[4].data,0xA5,cells*8);
        std::memset(buffers[5].data,0xA5,nodes*16);if(!keepState)std::memset(buffers[6].data,0xA5,sizeof(Global));std::memset(buffers[8].data,0xA5,count*sizeof(scene[0]));std::memset(buffers[10].data,0xFF,count*16);
        if(integrate&&!keepState)static_cast<Global*>(buffers[6].data)->stepData[0]=0;
        auto* out=static_cast<impact::V4*>(buffers[7].data);for(uint32_t i=0;i<count;i++)out[i]={NAN,NAN,NAN,NAN};
        check(vkResetCommandBuffer(cmd,0));VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};check(vkBeginCommandBuffer(cmd,&begin));
        barrier(VK_PIPELINE_STAGE_2_HOST_BIT,VK_ACCESS_2_HOST_WRITE_BIT,VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,VK_ACCESS_2_SHADER_READ_BIT|VK_ACCESS_2_SHADER_WRITE_BIT);
        vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,pipeline);vkCmdBindDescriptorSets(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,layout,0,1,&set,0,nullptr);
        auto stage=[&](uint32_t stage,uint32_t gx,uint32_t shift=0,uint32_t level=0){
            Push p{count,groups,stage,shift,level,theta,integrate?h*.20f:soft,h};
            vkCmdPushConstants(cmd,layout,VK_SHADER_STAGE_COMPUTE_BIT,0,sizeof(p),&p);vkCmdDispatch(cmd,gx,1,1);
            barrier(VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,VK_ACCESS_2_SHADER_WRITE_BIT,VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,VK_ACCESS_2_SHADER_READ_BIT|VK_ACCESS_2_SHADER_WRITE_BIT);
        };
        if(integrate)impact::spatialStep(count,stage,radiate);
        else {impact::spatialTree(count,stage);stage(12,groups);}
        barrier(VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,VK_ACCESS_2_SHADER_WRITE_BIT,VK_PIPELINE_STAGE_2_HOST_BIT,VK_ACCESS_2_HOST_READ_BIT);
        check(vkEndCommandBuffer(cmd));VkSubmitInfo s{VK_STRUCTURE_TYPE_SUBMIT_INFO};s.commandBufferCount=1;s.pCommandBuffers=&cmd;
        auto start=std::chrono::steady_clock::now();check(vkQueueSubmit(queue,1,&s,VK_NULL_HANDLE));check(vkQueueWaitIdle(queue));
        double seconds=std::chrono::duration<double>(std::chrono::steady_clock::now()-start).count();
        auto gl=static_cast<const Global*>(buffers[6].data);
        std::vector<impact::V4> results(out,out+count);
        if(integrate){
            auto final=static_cast<const impact::Particle*>(buffers[0].data);
            if(reject){
                assert(gl->control[0]!=0&&gl->stepData[0]==0&&gl->stepData[3]>256.f);
                assert(std::memcmp(final,scene.data(),count*sizeof(scene[0]))==0);
                std::cout<<"PASS: neighbor cap refusal preserves the complete pre-step snapshot"<<std::endl;
                return results;
            }
            if(gl->control[0]!=0u)std::cerr<<"Refused: "<<gl->control[0]<<" status "<<gl->status[0]<<" cause "<<gl->control[3]<<" max neighbors "<<gl->control[1]<<" time "<<gl->stepData[0]<<" dt "<<gl->stepData[1]<<std::endl;
            assert(gl->control[0]==0&&gl->stepData[0]>0&&gl->stepData[1]<=.0021f&&gl->control[1]<=256&&gl->stepData[3]>=gl->control[1]);
            for(uint32_t i=0;i<count;i++){
                std::array<float,16> raw{};std::memcpy(raw.data(),&final[i],sizeof(raw));for(float v:raw)assert(std::isfinite(v));
                assert(final[i].pos.w==scene[i].pos.w&&std::memcmp(&final[i].home,&scene[i].home,16)==0);
                auto state=eos.rhoEnergy(impact::Material(uint32_t(final[i].therm.w)),final[i].therm.x,final[i].vel.w);
                assert(state.inRange&&std::abs(final[i].therm.z-state.temperature)<.002f*std::max(1.f,state.temperature));
                assert(std::abs(final[i].therm.y-state.pressure)<.003f*std::max(1e-6f,state.pressure));
            }
            assert(std::memcmp(final,scene.data(),count*sizeof(scene[0]))!=0);
            assert(gl->diagnosticMeta[2]==1&&gl->diagnosticMeta[3]==1);
            for(float a:gl->diagnostics)assert(std::isfinite(a));
            if(!impactRun&&!settling)std::cout<<count<<" particle adaptive KDK step: time "<<gl->stepData[0]<<", smoothing "<<gl->stepData[2]<<", max neighbors "<<gl->control[1]<<", software Vulkan "<<seconds<<"s"<<std::endl;
            return results;
        }
        if(bad){assert(gl->low[3]!=0);for(auto v:results)assert(v.x==0&&v.y==0&&v.z==0);return results;}
        assert(gl->low[3]==0&&gl->status[0]==0);
        assert(gl->domain[3]>0&&std::isfinite(gl->domain[3]));
        auto keys=static_cast<const Pair*>(buffers[2].data);std::vector<bool> seen(count);
        for(uint32_t i=0;i<count;i++){
            assert(keys[i].code<cells&&keys[i].index<count&&!seen[keys[i].index]);seen[keys[i].index]=true;
            if(i)assert(keys[i-1].code<keys[i].code||(keys[i-1].code==keys[i].code&&keys[i-1].index<keys[i].index));
        }
        double total=0;for(auto p:scene)total+=p.pos.w;
        auto root=static_cast<const impact::V4*>(buffers[5].data);
        assert(std::abs(root->w-total)<1e-5);
        for(auto v:results)assert(std::isfinite(v.x)&&std::isfinite(v.y)&&std::isfinite(v.z)&&std::isfinite(v.w));
        auto norm=[](impact::V4 v){return std::sqrt(impact::dot(v,v));};
        double sum=0,max=0;size_t samples=0;
        const uint32_t stride=std::max(1u,count/129);
        for(uint32_t i=0;i<count;i+=stride){
            double x=0,y=0,z=0;uint32_t neighbors=0;
            for(uint32_t j=0;j<count;j++)if(i!=j){
                double dx=double(scene[j].pos.x)-scene[i].pos.x,dy=double(scene[j].pos.y)-scene[i].pos.y,dz=double(scene[j].pos.z)-scene[i].pos.z;
                double q=dx*dx+dy*dy+dz*dz;
                if(q<double(2*h)*(2*h))neighbors++;
                q+=double(soft)*soft;double f=scene[j].pos.w/(q*std::sqrt(q));x+=dx*f;y+=dy*f;z+=dz*f;
            }
            impact::V4 exact{float(x),float(y),float(z),0};
            double e=norm(results[i]-exact)/std::max(.01,norm(exact));sum+=e*e;max=std::max(max,e);samples++;
            // One-ULP distance threshold differences are not allowed in
            // these generated fixtures; verify actual unbiased count.
            assert(uint32_t(results[i].w)==neighbors);
        }
        const double rms=std::sqrt(sum/samples);
        std::cout<<std::fixed<<std::setprecision(4)<<count<<" particles: "<<samples<<" sampled exact force/neighbor checks; RMS "<<100*rms<<"%, worst "<<100*max<<"%; max neighbors "<<gl->high[3]<<"; GPU dispatch (software device) "<<seconds<<"s"<<std::endl;
        assert(rms<.02&&max<.08);
        return results;
    };
    impact::Params params;params.count=2049;params.seed=882;
    if(prefix){
        uint32_t familyCount=0;vkGetPhysicalDeviceQueueFamilyProperties(physical,&familyCount,nullptr);std::vector<VkQueueFamilyProperties> families(familyCount);vkGetPhysicalDeviceQueueFamilyProperties(physical,&familyCount,families.data());
        VkQueryPool query{};const auto bits=families[family].timestampValidBits;
        if(bits){VkQueryPoolCreateInfo q{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};q.queryType=VK_QUERY_TYPE_TIMESTAMP;q.queryCount=2;check(vkCreateQueryPool(device,&q,nullptr,&query));}
        auto* offsets=static_cast<uint32_t*>(buffers[3].data);
        for(uint32_t groups:{1u,2u,3u,4u,5u,33u,65u,maxGroups}){
            std::vector<uint32_t> expected(16*groups);uint32_t total=0;
            for(uint32_t i=0;i<expected.size();i++){const uint32_t c=(i*31u+groups*13u)%65u;offsets[i]=c;expected[i]=total;total+=c;}
            check(vkResetCommandBuffer(cmd,0));VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};check(vkBeginCommandBuffer(cmd,&bi));
            if(query){vkCmdResetQueryPool(cmd,query,0,2);vkCmdWriteTimestamp(cmd,VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,query,0);}
            barrier(VK_PIPELINE_STAGE_2_HOST_BIT,VK_ACCESS_2_HOST_WRITE_BIT,VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,VK_ACCESS_2_SHADER_READ_BIT|VK_ACCESS_2_SHADER_WRITE_BIT);
            vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,pipeline);vkCmdBindDescriptorSets(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,layout,0,1,&set,0,nullptr);
            Push p{groups*64,groups,5,0,0,theta,soft,.1f};vkCmdPushConstants(cmd,layout,VK_SHADER_STAGE_COMPUTE_BIT,0,sizeof(p),&p);vkCmdDispatch(cmd,1,1,1);
            barrier(VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,VK_ACCESS_2_SHADER_WRITE_BIT,VK_PIPELINE_STAGE_2_HOST_BIT,VK_ACCESS_2_HOST_READ_BIT);
            if(query)vkCmdWriteTimestamp(cmd,VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,query,1);
            check(vkEndCommandBuffer(cmd));VkSubmitInfo sub{VK_STRUCTURE_TYPE_SUBMIT_INFO};sub.commandBufferCount=1;sub.pCommandBuffers=&cmd;
            check(vkQueueSubmit(queue,1,&sub,VK_NULL_HANDLE));check(vkQueueWaitIdle(queue));
            assert(std::equal(expected.begin(),expected.end(),offsets));
            std::cout<<groups<<" groups: "<<expected.size()<<" exact offsets";
            if(query){uint64_t ticks[2];check(vkGetQueryPoolResults(device,query,0,2,sizeof ticks,ticks,sizeof(uint64_t),VK_QUERY_RESULT_64_BIT));
                impact::GpuTiming timing;const uint32_t labels[]={5};assert(timing.collect(ticks,labels,bits,prop.limits.timestampPeriod,true));
                assert(timing.solver.count==1);std::cout<<"; measured software GPU "<<timing.solver.last<<" ms";}
            std::cout<<std::endl;
        }
        if(query)vkDestroyQueryPool(device,query,nullptr);else std::cout<<"Timestamp unavailable on this device\n";
        std::cout<<"PASS exact parallel radix prefixes, including uneven chunks and full 250k capacity\n";
    }else if(parity){
        params.count=250000;params.seed=17;
        auto scene=impact::profileScene(params,eos,impact::hydrostaticPlanet(eos,1,params.core),impact::hydrostaticPlanet(eos,params.massRatio,params.core)).particles;
        const float h=std::cbrt(4.19f/params.count)*1.3f;
        run(scene,h,false,true,false,false,true);
        std::ofstream out("parity-particles.bin",std::ios::binary);
        out.write(reinterpret_cast<const char*>(buffers[0].data),scene.size()*sizeof(scene[0]));
        // Include actual accepted clock, conservation and material state, but
        // exclude the new encounter-only diagnostics from the comparison.
        out.write(reinterpret_cast<const char*>(buffers[6].data),160);assert(out);
    }else if(encounters){
        std::vector<impact::Particle> scene(256);const float h=.04f,m=1e-6f,rho=m/(3.14159265f*h*h*h);
        auto gas=eos.rhoTemperature(impact::Material::Rock,rho,10000.f);assert(gas.inRange);
        for(uint32_t i=0;i<scene.size();i++){
            auto& p=scene[i];p.pos={float(i%8),float(i/8%8),float(i/64),m};
            p.vel.w=gas.u;p.therm={rho,gas.pressure,gas.temperature,0};p.home.w=0;
        }
        scene[1].pos={.02f,0,0,m};
        run(scene,h,false,true);auto state=static_cast<Global*>(buffers[6].data);
        assert(state->encounter[3]==0); // same-origin neighbors never qualify
        scene[1].home.w=1;
        run(scene,h,false,true,false,true);assert(state->encounter[3]==1&&std::bit_cast<float>(state->encounter[2])==state->stepData[0]);
        float first=std::bit_cast<float>(state->encounter[2]);
        run(scene,h,false,true,false,true);assert(state->encounter[3]==1&&std::bit_cast<float>(state->encounter[2])==first);
        // A distinct origin sample outside one h is not a close encounter.
        scene[1].pos.x=1.f;
        run(scene,h,false,true,false,true);assert(state->encounter[3]==1&&state->encounter[0]==0);
        // Simulate a known separated interval, then another actual close pair.
        state->stepData[0]=std::bit_cast<float>(state->encounter[1])+.06f;
        scene[1].pos.x=.02f;
        run(scene,h,false,true,false,true);assert(state->encounter[3]==2&&std::bit_cast<float>(state->encounter[2])==state->stepData[0]);
        std::cout<<"PASS actual GPU cross-origin close encounters, same-origin exclusion, continuous contact one bookmark, rearmed after separation\n";
    }else if(settling){
        // A solitary planet has no incoming impact energy. Measure artificial
        // motion, thermal change and expansion for almost two dynamical times.
        params.count=2294;params.seed=17;
        auto pair=impact::profileScene(params,eos,impact::hydrostaticPlanet(eos,1,params.core),impact::hydrostaticPlanet(eos,params.massRatio,params.core)).particles;
        std::vector<impact::Particle> scene;
        for(auto p:pair)if(p.home.w==0){p.pos.x=p.home.x;p.pos.y=p.home.y;p.pos.z=p.home.z;p.vel.x=p.vel.y=p.vel.z=0;scene.push_back(p);}
        const auto initial=scene;const float h=std::cbrt(4.19f/scene.size())*1.3f;
        double time=0,peak=0,worstRms=0,worstR=0,worstFallback=0;
        for(int k=0;k<1600&&time<1.85;k++){
            run(scene,h,false,true,false,k>0,false);
            const auto* state=static_cast<const Global*>(buffers[6].data);
            std::memcpy(scene.data(),buffers[0].data,scene.size()*sizeof(scene[0]));time=state->stepData[0];
            double vrms=0,rmsR=0,mass=0,heat=0;
            for(size_t i=0;i<scene.size();++i){
                const auto&p=scene[i];mass+=p.pos.w;vrms+=p.pos.w*impact::dot(p.vel,p.vel);
                double radius=std::sqrt(impact::dot(p.pos,p.pos)),before=std::sqrt(impact::dot(initial[i].pos,initial[i].pos));
                rmsR+=p.pos.w*std::pow(radius-before,2);peak=std::max(peak,double(p.therm.z));heat+=p.pos.w*(p.vel.w-initial[i].vel.w);
            }
            vrms=std::sqrt(vrms/mass);rmsR=std::sqrt(rmsR/mass);
            worstFallback=std::max(worstFallback,double(state->status[3]));worstRms=std::max(worstRms,vrms);worstR=std::max(worstR,rmsR);
            if(k%100==0||time>=1.85)std::cout<<"SETTLING "<<time*805.468/60<<" min: RMS v "<<vrms*impact::earthRadius/805.468<<" m/s, RMS radial change "<<rmsR<<", peak T "<<peak<<", thermal delta "<<heat<<", fallback "<<state->status[3]<<std::endl;
        }
        std::cout<<"SETTLING RESULT "<<time*805.468/60<<" min, peak RMS v "<<worstRms*impact::earthRadius/805.468<<" m/s, peak radial RMS "<<worstR<<", peak T "<<peak<<", max fallbacks "<<worstFallback<<std::endl;
        assert(time>=1.85);
    }else if(interfaces){
        // Measure before large movement, so positions and EOS errors are not
        // conflated. Thresholds are below the old measured errors.
        for(uint32_t count:{2048u,8192u}){
            params.count=count;params.seed=17;
            auto scene=impact::profileScene(params,eos,impact::hydrostaticPlanet(eos,1,params.core),impact::hydrostaticPlanet(eos,params.massRatio,params.core)).particles;
            const float h=std::cbrt(4.19f/count)*1.3f;
            run(scene,h,false,true);
            const auto* out=static_cast<const impact::Particle*>(buffers[0].data);
            for(int body=0;body<2;body++)for(int mat=0;mat<2;mat++){
                double density=0,pressure=0,temp=0;uint32_t n=0;
                for(uint32_t i=0;i<count;i++)if(int(scene[i].home.w)==body&&int(scene[i].therm.w)==mat){
                    density+=std::pow(double(out[i].therm.x)/scene[i].therm.x-1.,2);
                    pressure+=std::pow(double(out[i].therm.y-scene[i].therm.y)*impact::pressureUnit/1e9,2);
                    temp+=std::pow(double(out[i].therm.z-scene[i].therm.z),2);++n;
                }
                density=std::sqrt(density/n);pressure=std::sqrt(pressure/n);temp=std::sqrt(temp/n);
                std::cout<<"interface "<<count<<" body "<<body<<" material "<<mat<<" RMS relative density "<<density<<", pressure GPa "<<pressure<<", T K "<<temp<<std::endl;
                assert(density<.08&&pressure<25.&&temp<800.);
            }
        }
        std::cout<<"PASS corrected continuum density, pressure and temperature after actual GPU step\n";
    }else if(impactRun){
        params.count=2048;params.angle=45;params.speed=1.08f;params.massRatio=.12f;params.seed=17;
        auto scene=impact::profileScene(params,eos,impact::hydrostaticPlanet(eos,1,params.core),impact::hydrostaticPlanet(eos,params.massRatio,params.core)).particles;
        const float h=std::cbrt(4.19f/params.count)*1.3f;
        double contact=-1,peak=0,lastTime=0;float worstEnergy=0,worstAngular=0;
        for(int k=0;k<1500;k++){
            run(scene,h,false,true,false,k>0,true);const auto* state=static_cast<const Global*>(buffers[6].data);
            std::memcpy(scene.data(),buffers[0].data,scene.size()*sizeof(scene[0]));lastTime=state->stepData[0];
            double e0=state->baseline[0],e=std::abs((double(state->diagnostics[0])+state->radiation[0]-e0)/std::max(std::abs(e0),1e-12));
            double l0=std::hypot(double(state->baseline[1]),double(state->baseline[2]),double(state->baseline[3]));double l=std::hypot(double(state->diagnostics[1])-state->baseline[1],double(state->diagnostics[2])-state->baseline[2],double(state->diagnostics[3])-state->baseline[3])/std::max(l0,1e-12);
            worstEnergy=std::max(worstEnergy,float(e));worstAngular=std::max(worstAngular,float(l));
            for(auto& p:scene)peak=std::max(peak,double(p.therm.z));
            if(contact<0&&k%10==0){double nearest=1e30;for(auto& a:scene)if(a.home.w==0)for(auto& b:scene)if(b.home.w==1){auto d=a.pos-b.pos;nearest=std::min(nearest,dot(d,d));}if(nearest<state->stepData[2]*state->stepData[2]){contact=lastTime;std::cout<<"ACTUAL cross-origin SPH close encounter at "<<contact*805.468/60<<" min\n";}}
            if(k%100==0)std::cout<<"IMPACT PROGRESS "<<k<<" steps; "<<lastTime*805.468/60<<" min, corrected energy drift "<<100*e<<"%, angular drift "<<100*l<<"%, peak T "<<peak<<"\n";
            if(contact>0&&lastTime-contact>.3)break;
        }
        std::cout<<"IMPACT RESULT time "<<lastTime*805.468/60<<" min, contact "<<contact*805.468/60<<" min, worst corrected energy drift "<<100*worstEnergy<<"%, angular "<<100*worstAngular<<"%, peak temperature "<<peak<<" K\n";
        assert(contact>0&&lastTime-contact>.3&&worstEnergy<.05&&worstAngular<.02);
        const auto* state=static_cast<const Global*>(buffers[6].data);
        float observed=std::bit_cast<float>(state->encounter[2]);
        assert(state->encounter[3]>0&&observed>0&&observed<=lastTime);
        std::cout<<"Accepted GPU close encounter at "<<observed*805.468/60<<" min; "<<state->encounter[3]<<" episodes\n";
        if(impactPicture){
            std::ofstream capture("impact-picture.bin",std::ios::binary);
            float t=float(lastTime);uint32_t n=uint32_t(scene.size());
            capture.write(reinterpret_cast<const char*>(&t),sizeof(t));capture.write(reinterpret_cast<const char*>(&n),sizeof(n));
            capture.write(reinterpret_cast<const char*>(scene.data()),scene.size()*sizeof(impact::Particle));assert(capture);
        }
    }else if(shock){
        params.count=4097;params.seed=51;
        auto scene=impact::profileScene(params,eos,impact::hydrostaticPlanet(eos,1,params.core),impact::hydrostaticPlanet(eos,params.massRatio,params.core)).particles;
        // Build a genuinely converging, initially irrotational velocity
        // field from each body's actual local particle coordinates.
        for(auto& p:scene){p.vel.x=-3*p.home.x;p.vel.y=-3*p.home.y;p.vel.z=-3*p.home.z;}
        float h=std::cbrt(4.19f/params.count)*1.3f;run(scene,h,false,true);
        const auto* out=static_cast<const impact::Particle*>(buffers[0].data);const auto* state=static_cast<const Global*>(buffers[6].data);
        uint32_t marked=0;double impulses=0;
        for(uint32_t i=0;i<scene.size();i++){
            assert(std::isfinite(out[i].shockHeat)&&out[i].shockHeat>=0);
            if(out[i].shockHeat>0){assert(out[i].lastShockTime>0&&out[i].lastShockTime<=state->stepData[0]);++marked;impulses+=out[i].shockHeat*out[i].pos.w;}
            else assert(out[i].lastShockTime==-1);
        }
        assert(marked>scene.size()/2&&impulses>0);std::cout<<"Resolved dissipative impulse: "<<marked<<" samples, "<<impulses<<" code energy\n";
        // Exact save/reopen preserves chronological impulse values, not a
        // freshly synthesized visual effect.
        impact::SnapshotInfo info;info.params=params;info.time=state->stepData[0];info.h=h;info.contactMph=20000;
        auto file=std::filesystem::temp_directory_path()/("theia-shock-"+std::to_string(getpid())+".theia");
        impact::saveSnapshot(file,info,std::span<const impact::Particle>(out,scene.size()));auto opened=impact::loadSnapshot(file);std::filesystem::remove(file);
        assert(std::memcmp(out,opened.particles.data(),scene.size()*sizeof(scene[0]))==0);
        // A hot but spatially isolated set has no pairwise compression or
        // viscosity. Heat alone must never be mistaken for a shock.
        scene.assign(256,{});h=.04f;const float m=1e-6f,rho=m/(3.14159265f*h*h*h);auto gas=eos.rhoTemperature(impact::Material::Rock,rho,10000.f);assert(gas.inRange);
        for(uint32_t i=0;i<scene.size();i++){auto& p=scene[i];p.pos={float(i%8),float((i/8)%8),float(i/64),m};p.vel.w=gas.u;p.therm={rho,gas.pressure,gas.temperature,0};}
        run(scene,h,false,true);for(uint32_t i=0;i<scene.size();i++)assert(out[i].shockHeat==0&&out[i].lastShockTime==-1);
        std::cout<<"PASS measured viscosity heating markers, no false shock in isolated hot matter\n";
    }else if(cooling){
        params.count=4097;params.seed=37;
        auto scene=impact::profileScene(params,eos,impact::hydrostaticPlanet(eos,1,params.core),impact::hydrostaticPlanet(eos,params.massRatio,params.core)).particles;
        float h=std::cbrt(4.19f/params.count)*1.3f;
        for(auto& p:scene){auto hot=eos.rhoTemperature(impact::Material(uint32_t(p.therm.w)),p.therm.x,40000.f);assert(hot.inRange);p.vel.w=hot.u;p.therm.y=hot.pressure;p.therm.z=hot.temperature;}
        auto copied=[&]{auto* a=static_cast<const impact::Particle*>(buffers[0].data);return std::vector<impact::Particle>(a,a+scene.size());};
        run(scene,h,false,true);const auto uncooled=copied();
        run(scene,h,false,true,false,false,true);const auto cooled=copied();const auto state=*static_cast<const Global*>(buffers[6].data);
        const auto* keys=static_cast<const Pair*>(buffers[2].data);
        // Independent CPU line-of-sight census from actual GPU cell keys.
        // A cell contributes at most two faces per direction, including an
        // isolated single cell. No enclosed cell can contribute a face.
        struct Bounds {int lo=64,hi=-1;};std::array<std::array<Bounds,4096>,3> columns{};
        std::vector<double> mass(cells,0.);std::vector<uint32_t> cell(scene.size());
        auto xyz=[](uint32_t key){std::array<int,3> out{};for(uint32_t k=0;k<6;k++)for(uint32_t d=0;d<3;d++)out[d]|=((key>>(3*k+d))&1u)<<k;return out;};
        for(uint32_t k=0;k<scene.size();k++){auto [key,i]=keys[k];cell[i]=key;mass[key]+=uncooled[i].pos.w;auto a=xyz(key);
            for(uint32_t axis=0;axis<3;axis++){auto& line=columns[axis][a[(axis+1)%3]+64*a[(axis+2)%3]];line.lo=std::min(line.lo,a[axis]);line.hi=std::max(line.hi,a[axis]);}}
        double emitted=0,residual=0,requested=0;uint32_t exposed=0,shielded=0,limited=0;
        for(uint32_t i=0;i<scene.size();i++){
            const auto& a=uncooled[i];const auto& b=cooled[i];assert(std::memcmp(&a.pos,&b.pos,16)==0&&std::memcmp(&a.vel,&b.vel,12)==0);
            assert(a.therm.x==b.therm.x&&a.therm.w==b.therm.w&&a.vel.w>=b.vel.w);
            auto coords=xyz(cell[i]);int faces=0;
            for(uint32_t axis=0;axis<3;axis++){const auto& line=columns[axis][coords[(axis+1)%3]+64*coords[(axis+2)%3]];faces+=(coords[axis]==line.lo)+(coords[axis]==line.hi);}
            if(faces==0){++shielded;assert(a.vel.w==b.vel.w&&b.coolingResidual==0);continue;}++exposed;
            double width=2.*state.domain[3]/64,radius=std::cbrt(3.*a.pos.w/(4.*3.141592653589793*a.therm.x));
            double area=std::min((2./3.)*faces*width*width*a.pos.w/mass[cell[i]],4.*3.141592653589793*radius*radius);
            double want=4.961784251929006e-24*std::pow(double(a.therm.z),4)*area*state.stepData[1]/a.pos.w;
            auto cold=eos.rhoTemperature(impact::Material(uint32_t(a.therm.w)),a.therm.x,1.f);assert(cold.inRange);
            double cap=.05*std::max(0.,double(a.vel.w)-cold.u);if(want>cap)++limited;want=std::min(want,cap);
            double actual=double(a.vel.w)-b.vel.w;double total=actual+b.coolingResidual;
            assert(std::abs(total-want)<std::max(1e-11,0.002*want));
            emitted+=a.pos.w*actual;residual+=a.pos.w*b.coolingResidual;requested+=a.pos.w*want;
        }
        assert(exposed>0&&shielded>0&&emitted>0&&residual>=0);
        assert(std::abs(emitted+residual-requested)<.002*requested);
        assert(std::abs(state.radiation[0]-emitted)<.002*emitted&&state.radiation[0]==state.radiation[1]&&state.radiation[2]==float(limited));
        std::cout<<"Cooling: "<<exposed<<" exposed, "<<shielded<<" shielded; emitted "<<emitted<<", carried "<<residual<<", independent request "<<requested<<", limited "<<limited<<"\n";
        // A persisted partial-ULP residual and the total loss must survive
        // reopening so the next radiating step is bit-identical.
        impact::SnapshotInfo info;info.params=params;info.time=state.stepData[0];info.h=h;info.contactMph=20000;
        std::copy_n(state.baseline,4,info.baseline);std::copy_n(state.diagnostics,4,info.diagnostics);std::copy_n(state.diagnosticMeta,4,info.diagnosticMeta);
        info.escapedEnergy=state.radiation[0];info.escapedCorrection=state.radiation[3];
        auto file=std::filesystem::temp_directory_path()/("theia-cooled-"+std::to_string(getpid())+".theia");
        impact::saveSnapshot(file,info,cooled);auto opened=impact::loadSnapshot(file);std::filesystem::remove(file);
        run(cooled,h,false,true,false,true,true);auto expected=copied();auto expectedState=*static_cast<const Global*>(buffers[6].data);
        Global restored{};restored.stepData[0]=opened.info.time;std::copy_n(opened.info.baseline,4,restored.baseline);std::copy_n(opened.info.diagnostics,4,restored.diagnostics);std::copy_n(opened.info.diagnosticMeta,4,restored.diagnosticMeta);restored.radiation[0]=opened.info.escapedEnergy;restored.radiation[3]=opened.info.escapedCorrection;
        std::memcpy(buffers[6].data,&restored,sizeof(restored));run(opened.particles,h,false,true,false,true,true);
        assert(std::memcmp(expected.data(),buffers[0].data,expected.size()*sizeof(expected[0]))==0);
        assert(std::memcmp(expectedState.radiation,static_cast<const Global*>(buffers[6].data)->radiation,16)==0);
        std::cout<<"PASS opaque-surface exposure, Stefan-Boltzmann energy ledger, sub-ULP residual and exact saved continuation\n";
    }else if(continuity){
        params.count=4097;params.seed=17;
        auto earth=impact::hydrostaticPlanet(eos,1,params.core),theia=impact::hydrostaticPlanet(eos,params.massRatio,params.core);
        auto scene=impact::profileScene(params,eos,earth,theia).particles;
        const float h=std::cbrt(4.19f/params.count)*1.3f;
        auto diagnostic=[&](const std::vector<impact::Particle>& particles){
            auto d=impact::diagnostics(particles,h*.20f);
            for(const auto& p:particles)d.energy+=double(p.pos.w)*p.vel.w;
            return d;
        };
        auto before=diagnostic(scene);double elapsed=0;
        for(int k=0;k<24;k++){
            run(scene,h,false,true,false,k>0);
            auto g=static_cast<const Global*>(buffers[6].data);elapsed=g->stepData[0];
            std::memcpy(scene.data(),buffers[0].data,scene.size()*sizeof(scene[0]));
            if(k==11){
                // Branch from an actual saved and decompressed frame. Hidden
                // scratch buffers must never be needed to recreate its next step.
                impact::SnapshotInfo info;info.params=params;info.time=float(elapsed);info.h=h;info.contactMph=20000;
                std::copy_n(g->baseline,4,info.baseline);std::copy_n(g->diagnostics,4,info.diagnostics);std::copy_n(g->diagnosticMeta,4,info.diagnosticMeta);
                auto file=std::filesystem::temp_directory_path()/("theia-live-"+std::to_string(getpid())+".theia");
                impact::saveSnapshot(file,info,scene);auto opened=impact::loadSnapshot(file);std::filesystem::remove(file);
                run(scene,h,false,true,false,true);
                std::vector<impact::Particle> reference(scene.size());std::memcpy(reference.data(),buffers[0].data,reference.size()*sizeof(reference[0]));
                const Global expected=*g;
                Global restored{};restored.stepData[0]=opened.info.time;
                std::copy_n(opened.info.baseline,4,restored.baseline);std::copy_n(opened.info.diagnostics,4,restored.diagnostics);std::copy_n(opened.info.diagnosticMeta,4,restored.diagnosticMeta);
                std::memcpy(buffers[6].data,&restored,sizeof(restored));
                run(opened.particles,h,false,true,false,true);
                assert(std::memcmp(reference.data(),buffers[0].data,reference.size()*sizeof(reference[0]))==0);
                assert(g->stepData[0]==expected.stepData[0]&&std::memcmp(g->baseline,expected.baseline,16)==0&&std::memcmp(g->diagnostics,expected.diagnostics,16)==0);
                scene=std::move(reference);elapsed=g->stepData[0];++k;
                std::cout<<"PASS saved-frame branch reproduces the complete next GPU step exactly\n";
            }
        }
        auto after=diagnostic(scene);
        double e=std::abs(after.energy-before.energy)/std::max(std::abs(before.energy),1e-12);
        double l=std::abs(after.angular-before.angular)/std::max(std::abs(before.angular),1e-12);
        std::cout<<"24 consecutive material steps; time "<<elapsed<<", energy drift "<<100*e<<"%, angular momentum drift "<<100*l<<"%\n";
        assert(e<.005&&l<.005);
        auto state=static_cast<const Global*>(buffers[6].data);
        const double e0=state->baseline[0],e1=state->diagnostics[0];
        const double L0=std::hypot(double(state->baseline[1]),double(state->baseline[2]),double(state->baseline[3]));
        const double L1=std::hypot(double(state->diagnostics[1]),double(state->diagnostics[2]),double(state->diagnostics[3]));
        const double eLive=std::abs(e1-e0)/std::max(std::abs(e0),1e-12);
        const double lLive=std::hypot(double(state->diagnostics[1])-state->baseline[1],double(state->diagnostics[2])-state->baseline[2],double(state->diagnostics[3])-state->baseline[3])/std::max(L0,1e-12);
        std::cout<<"GPU estimated drift "<<100*eLive<<"% energy, "<<100*lLive<<"% angular; E baseline "<<e0<<" vs exact "<<before.energy<<'\n';
        assert(std::abs(e0-before.energy)<.005*std::max(.01,std::abs(before.energy)));
        assert(std::abs(e1-after.energy)<.005*std::max(.01,std::abs(after.energy)));
        assert(std::abs(L0-before.angular)<1e-5&&std::abs(L1-after.angular)<1e-5);
        assert(eLive<.005&&lLive<.005);
    }else{
    auto scene=impact::makeScene(params);auto first=run(scene,.1f),second=run(scene,.1f);
    assert(std::memcmp(first.data(),second.data(),first.size()*sizeof(first[0]))==0);
    for(auto& p:scene)p.pos.x=std::nextafter(p.pos.x,std::numeric_limits<float>::infinity());
    run(scene,.1f);
    params.count=65;auto cluster=impact::makeScene(params);
    for(auto& p:cluster){p.pos.x=p.pos.y=p.pos.z=0;}
    auto c=run(cluster,.01f);for(auto a:c)assert(a.x==0&&a.y==0&&a.z==0&&a.w==64);
    cluster[0].pos.x=NAN;run(cluster,.01f,true);
    auto earth=impact::hydrostaticPlanet(eos,1,params.core),theia=impact::hydrostaticPlanet(eos,params.massRatio,params.core);
    params.count=4097;auto small=impact::profileScene(params,eos,earth,theia).particles;run(small,std::cbrt(4.19f/params.count)*1.3f,false,true);
    params.count=300;auto dense=impact::makeScene(params);for(auto& v:dense)v.pos.x=v.pos.y=v.pos.z=0.;
    run(dense,.01f,false,true,true);
    params.count=capacity;auto large=impact::profileScene(params,eos,earth,theia).particles;run(large,.04f);run(large,std::cbrt(4.19f/params.count)*1.3f,false,true,false,false,true);
    }
    vkDestroyCommandPool(device,cmdpool,nullptr);vkDestroyPipeline(device,pipeline,nullptr);vkDestroyShaderModule(device,shader,nullptr);vkDestroyPipelineLayout(device,layout,nullptr);vkDestroyDescriptorPool(device,pool,nullptr);vkDestroyDescriptorSetLayout(device,setLayout,nullptr);
    for(auto b:buffers){vkUnmapMemory(device,b.memory);vkDestroyBuffer(device,b.buffer,nullptr);vkFreeMemory(device,b.memory,nullptr);}
    vkDestroyDevice(device,nullptr);destroyDebug(instance,messenger,nullptr);vkDestroyInstance(instance,nullptr);
    assert(errors==0);std::cout<<"PASS: GPU spatial index, tree gravity, exact sampled neighbor counts, deterministic ordering, invalid input and synchronization validation\n";
}
