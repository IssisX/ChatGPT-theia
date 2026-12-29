#define VK_USE_PLATFORM_ANDROID_KHR
#include <vulkan/vulkan.h>
#include <android/native_window_jni.h>
#include <android/asset_manager_jni.h>
#include <android/log.h>
#include <jni.h>
#include <vector>
#include <stdexcept>
#include <cstring>
#include <string>
#include <algorithm>
#include <cmath>
#include "physics.h"
#include "spatial_schedule.h"
#include "planet_profile.h"
#include "run_snapshot.h"
#include "replay_ring.h"
#include "orbit_preview.h"
#include "gpu_timing.h"
#include "camera_fit.h"
#include <sstream>
#include <iomanip>
#include <memory>
#include <optional>

namespace {
void check(VkResult r,const char* what){if(r!=VK_SUCCESS)throw std::runtime_error(std::string(what)+" ("+std::to_string(r)+")");}
struct Buffer { VkBuffer b=VK_NULL_HANDLE; VkDeviceMemory mem=VK_NULL_HANDLE; void* map=nullptr; };
struct SimPush { uint32_t count,stage; float dt,h,soft,cooling,spare,spare2; };
struct DrawPush { float yaw,pitch,zoom,aspect, size,view,replayBlend,surface, shownTime=0,replay=0,reserved0=0,targetX=0; };
static_assert(sizeof(SimPush)==32&&sizeof(DrawPush)==48);
class Engine {
public:
    AAssetManager* assets;
    VkInstance instance=VK_NULL_HANDLE;
    VkPhysicalDevice phys=VK_NULL_HANDLE;
    VkDevice device=VK_NULL_HANDLE;
    VkQueue queue=VK_NULL_HANDLE;
    PFN_vkCmdPipelineBarrier2 cmdPipelineBarrier2=nullptr;
    PFN_vkCmdBeginRendering cmdBeginRendering=nullptr;
    PFN_vkCmdEndRendering cmdEndRendering=nullptr;
    uint32_t family=0;
    VkSurfaceKHR surface=VK_NULL_HANDLE;
    ANativeWindow* window=nullptr;
    VkSwapchainKHR swap=VK_NULL_HANDLE;
    VkFormat format=VK_FORMAT_UNDEFINED;
    VkExtent2D extent{};
    std::vector<VkImage> images;
    std::vector<VkImageView> views;
    VkImage depth=VK_NULL_HANDLE;
    VkDeviceMemory depthMem=VK_NULL_HANDLE;
    VkImageView depthView=VK_NULL_HANDLE;
    VkCommandPool cmdPool=VK_NULL_HANDLE;
    VkCommandBuffer cmd=VK_NULL_HANDLE;
    VkSemaphore acquired=VK_NULL_HANDLE, rendered=VK_NULL_HANDLE;
    VkFence fence=VK_NULL_HANDLE;
    Buffer particles, forces;
    VkDescriptorSetLayout setLayout=VK_NULL_HANDLE;
    VkDescriptorPool setPool=VK_NULL_HANDLE;
    VkDescriptorSet set=VK_NULL_HANDLE;
    VkPipelineLayout layout=VK_NULL_HANDLE;
    VkPipeline graphics=VK_NULL_HANDLE, surfaceParticles=VK_NULL_HANDLE, surfaceVapor=VK_NULL_HANDLE, surfaceComposite=VK_NULL_HANDLE, previewPipe=VK_NULL_HANDLE;
    Buffer previewLines{};
    VkDescriptorSetLayout previewLayout=VK_NULL_HANDLE;
    VkDescriptorPool previewPool=VK_NULL_HANDLE;
    VkDescriptorSet previewSet=VK_NULL_HANDLE;
    VkPipelineLayout previewPL=VK_NULL_HANDLE;
    static constexpr uint32_t previewCapacity=256;
    uint32_t previewCount=0;
    float forecastMinutes=NAN,forecastMiles=NAN;
    VkImage surfaceColor=VK_NULL_HANDLE;
    VkDeviceMemory surfaceMemory=VK_NULL_HANDLE;
    VkImageView surfaceView=VK_NULL_HANDLE;
    VkSampler surfaceSampler=VK_NULL_HANDLE;
    VkDescriptorSetLayout surfaceLayout=VK_NULL_HANDLE;
    VkDescriptorPool surfacePool=VK_NULL_HANDLE;
    VkDescriptorSet surfaceSet=VK_NULL_HANDLE;
    VkPipelineLayout surfacePL=VK_NULL_HANDLE;
    bool surfaceReady=false,depthRead=false;
    static constexpr VkFormat surfaceFormat=VK_FORMAT_R16G16B16A16_SFLOAT;
    VkDescriptorSetLayout spatialLayout=VK_NULL_HANDLE;
    VkDescriptorPool spatialPool=VK_NULL_HANDLE;
    VkDescriptorSet spatialSet=VK_NULL_HANDLE;
    VkPipelineLayout spatialPL=VK_NULL_HANDLE;
    VkPipeline spatial=VK_NULL_HANDLE;
    std::array<Buffer,8> spatialBuffers{}; // key ping-pong, offsets, ranges, moments, state, backup, hydro
    Buffer materialBuffer{};VkDeviceSize materialBytes=0;
    std::unique_ptr<impact::EosTable> eos;
    impact::PlanetProfile earthProfile,theiaProfile;float profileRatio=-1,profileCore=-1;
    uint32_t frameSerial=0;
    VkQueryPool timestampPool=VK_NULL_HANDLE;
    uint32_t timestampBits=0,timingCount=0;
    float timestampNs=0;
    std::array<uint32_t,impact::GpuTiming::capacity-1> timingLabels{};
    bool timingOverflow=false;
    impact::GpuTiming gpuTiming{};
    uint64_t acceptedSteps=0,refusedSteps=0;
    uint32_t worstNeighbors=0,lastInterfaceFallback=0;
    float lastDt=0;
    int hottest=0;
    impact::Params params;
    float time=0,h=.16f,contactMph=0;
    float energyDrift=NAN,angularDrift=NAN;
    float escapedEnergy=0,lastRadiated=0,lastCoolingLimited=0;
    bool depthReady=false, running=false, swapDirty=false, pristineApproach=false;
    std::string error;
    impact::ReplayRing replay{96u*1024u*1024u,512,true};
    bool replaying=false,replayPairDistinct=false;
    float replayTime=0,replayBlend=0,lastCapture=-1;
    uint32_t lastCapturedEncounter=0;
    DrawPush lastPicture{};
    impact::ApproachFrame approachFrame{};
    float cameraTargetX=0.f;
    Buffer replayA{},replayB{};
    std::shared_ptr<const impact::ReplayFrame> aFrame,bFrame;
    explicit Engine(AAssetManager* a):assets(a){}
    ~Engine(){shutdown();}
    uint32_t memoryType(uint32_t bits,VkMemoryPropertyFlags flags){
        VkPhysicalDeviceMemoryProperties m;vkGetPhysicalDeviceMemoryProperties(phys,&m);
        for(uint32_t i=0;i<m.memoryTypeCount;i++)if((bits&(1u<<i))&&(m.memoryTypes[i].propertyFlags&flags)==flags)return i;
        throw std::runtime_error("Required Vulkan memory unavailable");
    }
    void destroyBuffer(Buffer& b){
        if(b.map)vkUnmapMemory(device,b.mem);
        if(b.b)vkDestroyBuffer(device,b.b,nullptr);
        if(b.mem)vkFreeMemory(device,b.mem,nullptr);
        b={};
    }
    Buffer makeBuffer(VkDeviceSize size,VkBufferUsageFlags usage,bool mapped){
        Buffer b;VkBufferCreateInfo bi{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};bi.size=size;bi.usage=usage;bi.sharingMode=VK_SHARING_MODE_EXCLUSIVE;
        check(vkCreateBuffer(device,&bi,nullptr,&b.b),"create buffer");
        try{
            VkMemoryRequirements req;vkGetBufferMemoryRequirements(device,b.b,&req);
            VkMemoryAllocateInfo mi{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};mi.allocationSize=req.size;
            mi.memoryTypeIndex=memoryType(req.memoryTypeBits,mapped?(VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT):VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
            check(vkAllocateMemory(device,&mi,nullptr,&b.mem),"allocate buffer");check(vkBindBufferMemory(device,b.b,b.mem,0),"bind buffer");
            if(mapped)check(vkMapMemory(device,b.mem,0,size,0,&b.map),"map buffer");
        }catch(...){destroyBuffer(b);throw;}
        return b;
    }
    VkShaderModule shader(const char* name){
        std::string path=std::string("shaders/")+name+".spv";
        AAsset* a=AAssetManager_open(assets,path.c_str(),AASSET_MODE_BUFFER);
        if(!a)throw std::runtime_error("Missing shader "+path);
        size_t n=AAsset_getLength(a);std::vector<uint32_t> words((n+3)/4);
        int got=AAsset_read(a,words.data(),n);AAsset_close(a);
        if(got<0||size_t(got)!=n||n%4)throw std::runtime_error("Invalid SPIR-V "+path);
        VkShaderModuleCreateInfo si{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};si.codeSize=n;si.pCode=words.data();
        VkShaderModule s;check(vkCreateShaderModule(device,&si,nullptr,&s),"shader module");return s;
    }
    void createInstance(){
        VkApplicationInfo ai{VK_STRUCTURE_TYPE_APPLICATION_INFO};ai.pApplicationName="Theia";ai.apiVersion=VK_API_VERSION_1_3;
        const char* ex[]={VK_KHR_SURFACE_EXTENSION_NAME,VK_KHR_ANDROID_SURFACE_EXTENSION_NAME};
        VkInstanceCreateInfo ci{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};ci.pApplicationInfo=&ai;ci.enabledExtensionCount=2;ci.ppEnabledExtensionNames=ex;
        check(vkCreateInstance(&ci,nullptr,&instance),"Vulkan 1.3 instance");
    }
    void createSurface(ANativeWindow* w){
        window=w;VkAndroidSurfaceCreateInfoKHR si{VK_STRUCTURE_TYPE_ANDROID_SURFACE_CREATE_INFO_KHR};si.window=w;
        check(vkCreateAndroidSurfaceKHR(instance,&si,nullptr,&surface),"Android surface");
    }
    void createDevice(){
        uint32_t n=0;check(vkEnumeratePhysicalDevices(instance,&n,nullptr),"enumerate GPUs");
        std::vector<VkPhysicalDevice> list(n);check(vkEnumeratePhysicalDevices(instance,&n,list.data()),"enumerate GPUs");
        for(auto d:list){
            VkPhysicalDeviceProperties p;vkGetPhysicalDeviceProperties(d,&p);
            if(p.apiVersion<VK_API_VERSION_1_3||p.limits.maxPerStageDescriptorStorageBuffers<2||p.limits.maxComputeWorkGroupInvocations<64)continue;
            VkPhysicalDeviceVulkan13Features f13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
            VkPhysicalDeviceFeatures2 f2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};f2.pNext=&f13;vkGetPhysicalDeviceFeatures2(d,&f2);
            if(!f13.dynamicRendering||!f13.synchronization2)continue;
            uint32_t count=0;vkGetPhysicalDeviceQueueFamilyProperties(d,&count,nullptr);std::vector<VkQueueFamilyProperties> q(count);vkGetPhysicalDeviceQueueFamilyProperties(d,&count,q.data());
            for(uint32_t i=0;i<count;i++){
                VkBool32 present=0;vkGetPhysicalDeviceSurfaceSupportKHR(d,i,surface,&present);
                if(present&&(q[i].queueFlags&(VK_QUEUE_GRAPHICS_BIT|VK_QUEUE_COMPUTE_BIT))==(VK_QUEUE_GRAPHICS_BIT|VK_QUEUE_COMPUTE_BIT)){phys=d;family=i;timestampBits=q[i].timestampValidBits;timestampNs=p.limits.timestampPeriod;break;}
            }
            if(phys)break;
        }
        if(!phys)throw std::runtime_error("No Vulkan 1.3 graphics/compute/present queue");
        float one=1;VkDeviceQueueCreateInfo qi{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};qi.queueFamilyIndex=family;qi.queueCount=1;qi.pQueuePriorities=&one;
        VkPhysicalDeviceVulkan13Features f{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};f.dynamicRendering=VK_TRUE;f.synchronization2=VK_TRUE;
        const char* ext[]={VK_KHR_SWAPCHAIN_EXTENSION_NAME};
        VkDeviceCreateInfo ci{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};ci.pNext=&f;ci.queueCreateInfoCount=1;ci.pQueueCreateInfos=&qi;ci.enabledExtensionCount=1;ci.ppEnabledExtensionNames=ext;
        check(vkCreateDevice(phys,&ci,nullptr,&device),"create device");vkGetDeviceQueue(device,family,0,&queue);
        cmdPipelineBarrier2=reinterpret_cast<PFN_vkCmdPipelineBarrier2>(vkGetDeviceProcAddr(device,"vkCmdPipelineBarrier2"));
        cmdBeginRendering=reinterpret_cast<PFN_vkCmdBeginRendering>(vkGetDeviceProcAddr(device,"vkCmdBeginRendering"));
        cmdEndRendering=reinterpret_cast<PFN_vkCmdEndRendering>(vkGetDeviceProcAddr(device,"vkCmdEndRendering"));
        if(!cmdPipelineBarrier2||!cmdBeginRendering||!cmdEndRendering)throw std::runtime_error("Vulkan 1.3 device commands unavailable");
        VkCommandPoolCreateInfo cp{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};cp.flags=VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;cp.queueFamilyIndex=family;
        check(vkCreateCommandPool(device,&cp,nullptr,&cmdPool),"command pool");
        VkCommandBufferAllocateInfo ca{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};ca.commandPool=cmdPool;ca.level=VK_COMMAND_BUFFER_LEVEL_PRIMARY;ca.commandBufferCount=1;
        check(vkAllocateCommandBuffers(device,&ca,&cmd),"command buffer");
        if(timestampBits>0&&timestampNs>0){
            VkQueryPoolCreateInfo q{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};q.queryType=VK_QUERY_TYPE_TIMESTAMP;q.queryCount=impact::GpuTiming::capacity;
            if(vkCreateQueryPool(device,&q,nullptr,&timestampPool)!=VK_SUCCESS)timestampPool=VK_NULL_HANDLE;
        }
        VkSemaphoreCreateInfo si{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};check(vkCreateSemaphore(device,&si,nullptr,&acquired),"acquire semaphore");check(vkCreateSemaphore(device,&si,nullptr,&rendered),"render semaphore");
        VkFenceCreateInfo fi{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};fi.flags=VK_FENCE_CREATE_SIGNALED_BIT;check(vkCreateFence(device,&fi,nullptr,&fence),"fence");
        VkDescriptorSetLayoutBinding bindings[2]={{0,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,1,VK_SHADER_STAGE_COMPUTE_BIT|VK_SHADER_STAGE_VERTEX_BIT,nullptr},{1,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,1,VK_SHADER_STAGE_VERTEX_BIT,nullptr}};
        VkDescriptorSetLayoutCreateInfo sl{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};sl.bindingCount=2;sl.pBindings=bindings;
        check(vkCreateDescriptorSetLayout(device,&sl,nullptr,&setLayout),"descriptor layout");
        VkDescriptorPoolSize ps{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,2};VkDescriptorPoolCreateInfo pi{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};pi.maxSets=1;pi.poolSizeCount=1;pi.pPoolSizes=&ps;
        check(vkCreateDescriptorPool(device,&pi,nullptr,&setPool),"descriptor pool");VkDescriptorSetAllocateInfo sa{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};sa.descriptorPool=setPool;sa.descriptorSetCount=1;sa.pSetLayouts=&setLayout;
        check(vkAllocateDescriptorSets(device,&sa,&set),"descriptor set");
        VkPushConstantRange push{VK_SHADER_STAGE_COMPUTE_BIT|VK_SHADER_STAGE_VERTEX_BIT,0,sizeof(DrawPush)};VkPipelineLayoutCreateInfo pl{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};pl.setLayoutCount=1;pl.pSetLayouts=&setLayout;pl.pushConstantRangeCount=1;pl.pPushConstantRanges=&push;
        check(vkCreatePipelineLayout(device,&pl,nullptr,&layout),"pipeline layout");
        createPreviewGpu();
        reset(params);
    }
    void resetMeasurement(){gpuTiming={};acceptedSteps=refusedSteps=0;worstNeighbors=0;lastInterfaceFallback=0;lastDt=0;hottest=0;escapedEnergy=lastRadiated=lastCoolingLimited=0;}
    void beginTiming(bool enabled){
        timingCount=0;timingOverflow=false;
        if(!timestampPool||!enabled)return;
        vkCmdResetQueryPool(cmd,timestampPool,0,impact::GpuTiming::capacity);
        vkCmdWriteTimestamp(cmd,VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,timestampPool,timingCount++);
    }
    void markTiming(uint32_t stage){
        if(!timestampPool||!timingCount)return;
        if(timingCount>=impact::GpuTiming::capacity){timingOverflow=true;return;}
        timingLabels[timingCount-1]=stage;
        vkCmdWriteTimestamp(cmd,VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,timestampPool,timingCount++);
    }
    void finishTiming(bool solving){
        if(!timestampPool||timingOverflow||timingCount<2)return;
        std::array<uint64_t,impact::GpuTiming::capacity> ticks{};
        if(vkGetQueryPoolResults(device,timestampPool,0,timingCount,timingCount*sizeof(uint64_t),ticks.data(),sizeof(uint64_t),VK_QUERY_RESULT_64_BIT)==VK_SUCCESS)
            gpuTiming.collect(std::span<const uint64_t>(ticks.data(),timingCount),std::span<const uint32_t>(timingLabels.data(),timingCount-1),timestampBits,timestampNs,solving);
    }
    std::string clumpReport() const {
        auto found=replay.latestAnalysis(replaying?replayTime:time);
        return found?impact::describeClumps(*found):"Clump analysis pending.";
    }
    std::vector<float> clumpMarkers() const {
        const float shown=replaying?replayTime:time;auto found=replay.latestAnalysis(shown);if(!found)return {};
        const auto* a=static_cast<const impact::Particle*>(replaying?replayA.map:particles.map);
        const auto* b=static_cast<const impact::Particle*>(replaying&&replayPairDistinct?replayB.map:nullptr);
        if(!a)return {};
        const auto& pc=lastPicture;const impact::ClumpCamera camera{pc.yaw,pc.pitch,pc.zoom,pc.aspect,pc.size*1.25f,(uint32_t(pc.view)&8u)!=0,pc.surface>.5f,pc.targetX};
        auto markers=impact::projectClumpMarkers(*found,std::span<const impact::Particle>(a,params.count),b?std::span<const impact::Particle>(b,params.count):std::span<const impact::Particle>{},replayBlend,shown,camera);
        std::vector<float> out;for(const auto& m:markers)out.insert(out.end(),{m.x,m.y,float(m.id),float(m.kind)});return out;
    }
    std::string diagnostic() const {
        std::ostringstream out;out<<std::fixed<<std::setprecision(3);
        out<<"THEIA performance report\nGPU timing sampled: first 64 solver steps, then every 16th frame; paused views sampled every 60 frames. Worst means worst measured sample.\n";
        if(!phys){out<<"No Vulkan device active\n";return out.str();}
        VkPhysicalDeviceProperties p{};vkGetPhysicalDeviceProperties(phys,&p);
        out<<"GPU: "<<p.deviceName<<" | Vulkan "<<VK_VERSION_MAJOR(p.apiVersion)<<"."<<VK_VERSION_MINOR(p.apiVersion)<<"."<<VK_VERSION_PATCH(p.apiVersion)<<"\n"
           <<"Limits: "<<p.limits.maxPerStageDescriptorStorageBuffers<<" storage buffers/stage; "<<p.limits.maxStorageBufferRange<<" bytes/buffer\n"
           <<"Particles: "<<params.count<<"; viewport: "<<extent.width<<"x"<<extent.height<<"; surface: "<<(surfaceComposite?"supported":"unavailable")<<"\n"
           <<"Sim time: "<<time*805./60.<<" min; accepted steps: "<<acceptedSteps<<"; refused: "<<refusedSteps<<"; last dt: "<<lastDt*805.<<" s; maximum attempted neighbors: "<<worstNeighbors<<"\n"
           <<"Highest Android thermal status: "<<hottest<<"; energy drift incl. radiated energy (%): ";
        if(std::isfinite(energyDrift))out<<energyDrift;else out<<"not measured";
        out<<"; angular drift (%): ";if(std::isfinite(angularDrift))out<<angularDrift;else out<<"not measured";out<<"\n";
        out<<std::scientific<<"Opaque-surface radiation estimate, escaped J: "<<double(escapedEnergy)*impact::earthMass*impact::energyUnit<<"; last step J: "<<double(lastRadiated)*impact::earthMass*impact::energyUnit<<std::fixed<<"; limited particles last step: "<<lastCoolingLimited<<"\n";
        out<<"Last interface density fallback count (second half step): "<<lastInterfaceFallback<<"\n";
        if(!error.empty())out<<"Last refusal: "<<error<<"\n";
        if(!timestampPool){out<<"GPU hardware timestamps unavailable; no timing estimate fabricated.\n";return out.str();}
        auto line=[&](const char* name,const impact::TimingStat& t){if(t.count)out<<name<<": last "<<t.last<<" ms; avg "<<t.average()<<" ms; worst "<<t.worst<<" ms ("<<t.count<<" samples)\n";};
        line("Whole GPU frame",gpuTiming.frame);line("Solver work per step",gpuTiming.solver);
        static constexpr const char* names[]={"Bounds reset","Bounds","Domain","Keys","Histogram","Radix prefix","Radix scatter","Clear ranges","Ranges","Leaf moments","Tree parents","Gravity","Neighbor counts","Neighbor retry","Neighbor gate","Density and EOS","Pressure work","Time-step gate","First kick/drift","Second kick/EOS","Step setup","Backup","Drift gate","Commit clock","Rollback gate","Density gate","Diag partials","Diag final","Exposure clear","Sky-facing cells","Radiation","Interface density estimate","Interface EOS","Picture"};
        for(uint32_t k=0;k<=impact::GpuTiming::draw;k++)line(names[k],gpuTiming.group[k]);
        return out.str();
    }
    void createPreviewGpu(){
        previewLines=makeBuffer(previewCapacity*sizeof(impact::PreviewSegment),VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,true);
        VkDescriptorSetLayoutBinding b{0,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,1,VK_SHADER_STAGE_VERTEX_BIT,nullptr};
        VkDescriptorSetLayoutCreateInfo sl{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};sl.bindingCount=1;sl.pBindings=&b;check(vkCreateDescriptorSetLayout(device,&sl,nullptr,&previewLayout),"preview layout");
        VkDescriptorPoolSize size{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,1};VkDescriptorPoolCreateInfo pi{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};pi.maxSets=1;pi.poolSizeCount=1;pi.pPoolSizes=&size;check(vkCreateDescriptorPool(device,&pi,nullptr,&previewPool),"preview pool");
        VkDescriptorSetAllocateInfo a{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};a.descriptorPool=previewPool;a.descriptorSetCount=1;a.pSetLayouts=&previewLayout;check(vkAllocateDescriptorSets(device,&a,&previewSet),"preview set");
        VkDescriptorBufferInfo info{previewLines.b,0,previewCapacity*sizeof(impact::PreviewSegment)};VkWriteDescriptorSet w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};w.dstSet=previewSet;w.dstBinding=0;w.descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;w.descriptorCount=1;w.pBufferInfo=&info;vkUpdateDescriptorSets(device,1,&w,0,nullptr);
        VkPushConstantRange pc{VK_SHADER_STAGE_VERTEX_BIT,0,32};VkPipelineLayoutCreateInfo pl{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};pl.setLayoutCount=1;pl.pSetLayouts=&previewLayout;pl.pushConstantRangeCount=1;pl.pPushConstantRanges=&pc;check(vkCreatePipelineLayout(device,&pl,nullptr,&previewPL),"preview pipeline layout");
    }
    void setPreview(const impact::ApproachForecast& q){
        previewCount=q.segments.size()<=previewCapacity?uint32_t(q.segments.size()):0;
        if(previewCount)std::memcpy(previewLines.map,q.segments.data(),previewCount*sizeof(impact::PreviewSegment));
        forecastMinutes=q.hits?float(q.time*805./60.):NAN;
        forecastMiles=q.hits?float(q.parameter*3958.8):NAN;
    }
    void releaseSpatialBuffers(){for(auto& b:spatialBuffers)if(b.b)destroyBuffer(b);}
    void loadEos(){
        if(eos)return;
        struct CloseAsset {void operator()(AAsset* a)const{if(a)AAsset_close(a);}};
        std::unique_ptr<AAsset,CloseAsset> asset(AAssetManager_open(assets,"aneos.bin",AASSET_MODE_STREAMING));
        if(!asset)throw std::runtime_error("ANEOS material data missing");
        auto size=AAsset_getLength64(asset.get());
        VkPhysicalDeviceProperties prop{};vkGetPhysicalDeviceProperties(phys,&prop);
        if(size<=0||size%4||uint64_t(size)>prop.limits.maxStorageBufferRange)throw std::runtime_error("Material table exceeds GPU range");
        materialBuffer=makeBuffer(size,VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,true);
        try{
            size_t remaining=size,offset=0;
            while(remaining){
                int got=AAsset_read(asset.get(),static_cast<char*>(materialBuffer.map)+offset,std::min<size_t>(remaining,1<<20));
                if(got<=0)throw std::runtime_error("Truncated ANEOS material data");
                remaining-=size_t(got);offset+=size_t(got);
            }
            eos=std::make_unique<impact::EosTable>(std::span<const uint32_t>(static_cast<const uint32_t*>(materialBuffer.map),size_t(size)/4));
            materialBytes=size;
        }catch(...){destroyBuffer(materialBuffer);throw;}
    }
    void prepareSpatial(uint32_t count,Buffer newParticles,Buffer newForces,std::array<Buffer,8>& newSpatial){
        VkPhysicalDeviceProperties prop{};vkGetPhysicalDeviceProperties(phys,&prop);
        auto& lim=prop.limits;
        if(lim.maxPerStageDescriptorStorageBuffers<impact::spatialBindingCount||lim.maxDescriptorSetStorageBuffers<impact::spatialBindingCount||
           lim.maxComputeWorkGroupCount[0]<4096||lim.maxComputeWorkGroupSize[0]<64||lim.maxStorageBufferRange<std::max<VkDeviceSize>(materialBytes,count*sizeof(impact::Particle)))
            throw std::runtime_error("This GPU cannot fit the scalable solver buffers");
        if(!spatial){
            std::array<VkDescriptorSetLayoutBinding,impact::spatialBindingCount> bindings{};
            for(uint32_t i=0;i<bindings.size();i++)bindings[i]={i,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,1,VK_SHADER_STAGE_COMPUTE_BIT,nullptr};
            VkDescriptorSetLayoutCreateInfo sl{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};sl.bindingCount=bindings.size();sl.pBindings=bindings.data();
            check(vkCreateDescriptorSetLayout(device,&sl,nullptr,&spatialLayout),"spatial descriptor layout");
            VkDescriptorPoolSize ps{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,impact::spatialBindingCount};
            VkDescriptorPoolCreateInfo pool{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};pool.maxSets=1;pool.poolSizeCount=1;pool.pPoolSizes=&ps;
            check(vkCreateDescriptorPool(device,&pool,nullptr,&spatialPool),"spatial descriptor pool");
            VkDescriptorSetAllocateInfo sa{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};sa.descriptorPool=spatialPool;sa.descriptorSetCount=1;sa.pSetLayouts=&spatialLayout;
            check(vkAllocateDescriptorSets(device,&sa,&spatialSet),"spatial descriptor set");
            VkPushConstantRange pc{VK_SHADER_STAGE_COMPUTE_BIT,0,sizeof(impact::SpatialPush)};
            VkPipelineLayoutCreateInfo pl{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};pl.setLayoutCount=1;pl.pSetLayouts=&spatialLayout;pl.pushConstantRangeCount=1;pl.pPushConstantRanges=&pc;
            check(vkCreatePipelineLayout(device,&pl,nullptr,&spatialPL),"spatial pipeline layout");
            VkShaderModule s=shader("spatial.comp");VkComputePipelineCreateInfo cp{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};cp.layout=spatialPL;
            cp.stage={VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,nullptr,0,VK_SHADER_STAGE_COMPUTE_BIT,s,"main",nullptr};
            VkResult r=vkCreateComputePipelines(device,VK_NULL_HANDLE,1,&cp,nullptr,&spatial);vkDestroyShaderModule(device,s,nullptr);check(r,"spatial compute pipeline");
        }
        const std::array<VkDeviceSize,8> sizes{8ull*count,8ull*count,64ull*impact::blocks(count),8ull*impact::spatialCells,
            16ull*impact::spatialNodes,sizeof(impact::SpatialState),VkDeviceSize(count)*sizeof(impact::Particle),16ull*count};
        for(size_t i=0;i<sizes.size();i++)newSpatial[i]=makeBuffer(sizes[i],VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,i==5);
        std::memset(newSpatial[5].map,0,sizeof(impact::SpatialState));
        std::array<VkDescriptorBufferInfo,impact::spatialBindingCount> infos{};
        infos[0]={newParticles.b,0,VK_WHOLE_SIZE};for(uint32_t i=1;i<=6;i++)infos[i]={newSpatial[i-1].b,0,VK_WHOLE_SIZE};
        infos[7]={newForces.b,0,VK_WHOLE_SIZE};infos[8]={newSpatial[6].b,0,VK_WHOLE_SIZE};
        infos[9]={materialBuffer.b,0,materialBytes};infos[10]={newSpatial[7].b,0,VK_WHOLE_SIZE};
        std::array<VkWriteDescriptorSet,impact::spatialBindingCount> w{};
        for(uint32_t i=0;i<w.size();i++){w[i]={VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};w[i].dstSet=spatialSet;w[i].dstBinding=i;w[i].descriptorCount=1;w[i].descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;w[i].pBufferInfo=&infos[i];}
        vkUpdateDescriptorSets(device,w.size(),w.data(),0,nullptr);
    }
    void bindPicture(Buffer first,Buffer second,size_t count){
        VkDescriptorBufferInfo infos[2]={{first.b,0,count*sizeof(impact::Particle)},{second.b,0,count*sizeof(impact::Particle)}};
        VkWriteDescriptorSet w[2]{};
        for(uint32_t i=0;i<2;i++){w[i]={VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};w[i].dstSet=set;w[i].dstBinding=i;w[i].descriptorCount=1;w[i].descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;w[i].pBufferInfo=&infos[i];}
        vkUpdateDescriptorSets(device,2,w,0,nullptr);
    }
    void releaseReplayPicture(){
        destroyBuffer(replayA);destroyBuffer(replayB);aFrame.reset();bFrame.reset();replaying=false;replayPairDistinct=false;replayBlend=0;
    }
    // Allocate the replacement before retiring the current run. A failed
    // open or allocation leaves the previous particles and descriptors valid.
    void installParticles(std::span<const impact::Particle> scene,const impact::SpatialState& state){
        // Same particle count: the engine has already allocated exactly this
        // shape. Reset, reopen and branch can reuse it without allocation.
        if(particles.map&&spatialBuffers[5].map&&params.count==scene.size()){
            std::memcpy(particles.map,scene.data(),scene.size_bytes());
            std::memcpy(spatialBuffers[5].map,&state,sizeof(state));
            bindPicture(particles,particles,scene.size());releaseReplayPicture();return;
        }
        Buffer nextParticles{},nextForces{};std::array<Buffer,8> nextSpatial{};
        try{
            nextParticles=makeBuffer(scene.size_bytes(),VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,true);
            nextForces=makeBuffer(scene.size()*sizeof(impact::V4),VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,false);
            std::memcpy(nextParticles.map,scene.data(),scene.size_bytes());
            prepareSpatial(uint32_t(scene.size()),nextParticles,nextForces,nextSpatial);
            std::memcpy(nextSpatial[5].map,&state,sizeof(state));
        }catch(...){
            for(auto& b:nextSpatial)destroyBuffer(b);
            destroyBuffer(nextParticles);destroyBuffer(nextForces);throw;
        }
        bindPicture(nextParticles,nextParticles,scene.size());
        releaseSpatialBuffers();destroyBuffer(particles);destroyBuffer(forces);
        particles=nextParticles;forces=nextForces;spatialBuffers=nextSpatial;releaseReplayPicture();
    }
    void ensureProfiles(impact::Params p){
        if(profileRatio!=p.massRatio||profileCore!=p.core){
            auto earth=impact::hydrostaticPlanet(*eos,1.,p.core);
            auto theia=impact::hydrostaticPlanet(*eos,p.massRatio,p.core);
            earthProfile=std::move(earth);theiaProfile=std::move(theia);profileRatio=p.massRatio;profileCore=p.core;
        }
    }
    void reset(impact::Params p){
        if(!device){params=p;return;}
        p.count=std::clamp(p.count,256u,250000u);
        check(vkDeviceWaitIdle(device),"wait reset");
        loadEos();
        ensureProfiles(p);
        double contactSpeed=0;
        impact::SpatialState zero{};
        // The mapped particles are usable only if this is a known freshly
        // staged, never-stepped scene with the exact same body composition.
        // Angle/speed/spin change COM motion, not the lattice or thermal data.
        const bool reuse=particles.map&&spatialBuffers[5].map&&
            impact::canRestagePristine(pristineApproach,time,replaying,params,p);
        if(reuse){
            auto scene=std::span<impact::Particle>(static_cast<impact::Particle*>(particles.map),p.count);
            const auto approach=impact::approachStaging(p,earthProfile.radius,theiaProfile.radius);
            const auto previous=impact::approachStaging(params,earthProfile.radius,theiaProfile.radius);
            impact::restagePristine(scene,p,approach);
            try{setPreview(impact::predictApproach(scene,earthProfile.radius,theiaProfile.radius));}
            catch(...){impact::restagePristine(scene,params,previous);throw;}
            // No new buffers, no redundant self-copy, and no stale solver clock.
            std::memcpy(spatialBuffers[5].map,&zero,sizeof(zero));
            bindPicture(particles,particles,scene.size());releaseReplayPicture();
            contactSpeed=approach.contactSpeed;
        }else{
            auto initial=impact::profileScene(p,*eos,earthProfile,theiaProfile);
            auto forecast=impact::predictApproach(initial.particles,initial.earthRadius,initial.theiaRadius);
            installParticles(initial.particles,zero);setPreview(forecast);
            contactSpeed=initial.contactSpeed;
        }
        params=p;running=false;time=0;pristineApproach=true;energyDrift=angularDrift=NAN;frameSerial=0;error.clear();resetMeasurement();
        contactMph=float(contactSpeed*std::sqrt(impact::energyUnit)*2.236936292);
        h=std::cbrt(4.19f/float(params.count))*1.3f;
        const auto approach=impact::approachStaging(p,earthProfile.radius,theiaProfile.radius);
        approachFrame=impact::frameApproach(earthProfile.radius,theiaProfile.radius,approach.separation,p.massRatio,h);
        cameraTargetX=approachFrame.targetX;
        replay.reset();lastCapture=-1;lastCapturedEncounter=0;
    }
    void readDiagnostics(const impact::SpatialState& state){
        energyDrift=angularDrift=NAN;escapedEnergy=state.radiation[0];lastRadiated=state.radiation[1];lastCoolingLimited=state.radiation[2];
        if(state.diagnosticMeta[2]>0.5f&&state.diagnosticMeta[3]>0.5f){
            double E=state.baseline[0],es=state.diagnosticMeta[0];
            double L=std::hypot(double(state.baseline[1]),double(state.baseline[2]),double(state.baseline[3]));
            double ls=state.diagnosticMeta[1];
            energyDrift=std::abs(E)>std::max(1e-12,es*1e-6)?float(100.*(double(state.diagnostics[0])+double(state.radiation[0])-E)/std::abs(E)):NAN;
            angularDrift=L>std::max(1e-12,ls*1e-6)?float(100.*std::hypot(double(state.diagnostics[1])-state.baseline[1],double(state.diagnostics[2])-state.baseline[2],double(state.diagnostics[3])-state.baseline[3])/L):NAN;
        }
    }
    impact::SnapshotInfo snapshotInfo(float yaw,float pitch,float zoom,uint32_t view) const {
        impact::SpatialState state{};std::memcpy(&state,spatialBuffers[5].map,sizeof(state));
        impact::SnapshotInfo info;info.params=params;info.time=time;info.h=h;info.contactMph=contactMph;
        std::copy_n(state.baseline,4,info.baseline);std::copy_n(state.diagnostics,4,info.diagnostics);std::copy_n(state.diagnosticMeta,4,info.diagnosticMeta);
        info.escapedEnergy=state.radiation[0];info.escapedCorrection=state.radiation[3];
        info.lastContactTime=std::bit_cast<float>(state.encounter[1]);info.encounterTime=std::bit_cast<float>(state.encounter[2]);info.encounterCount=state.encounter[3];
        info.yaw=yaw;info.pitch=pitch;info.zoom=zoom;info.view=view;info.cameraTargetX=cameraTargetX;return info;
    }
    void capture(float yaw,float pitch,float zoom,uint32_t view){
        // At most one frame every 16 simulated seconds. A busy compressor
        // skips the capture and leaves the GPU and render worker moving.
        if(replaying||!particles.map||(lastCapture>=0&&time<=lastCapture))return;
        auto info=snapshotInfo(yaw,pitch,zoom,view);
        if(lastCapture>=0&&time-lastCapture<.02f&&info.encounterCount<=lastCapturedEncounter)return;
        if(replay.record(info,std::span<const impact::Particle>(static_cast<const impact::Particle*>(particles.map),params.count))){
            lastCapture=time;lastCapturedEncounter=info.encounterCount;
        }
    }
    std::shared_ptr<const impact::ReplayFrame> selectedFrame() const {
        return replayBlend<.5f||!bFrame?aFrame:bFrame;
    }
    void saveRun(const std::filesystem::path& path,float yaw,float pitch,float zoom,uint32_t view){
        if(!device||!particles.map)throw std::runtime_error("No live run to save");
        check(vkDeviceWaitIdle(device),"wait save");
        if(replaying){
            auto frame=selectedFrame();if(!frame)throw std::runtime_error("No recorded frame");
            auto saved=impact::ReplayRing::unpack(*frame);
            saved.info.yaw=yaw;saved.info.pitch=pitch;saved.info.zoom=zoom;saved.info.view=view;saved.info.cameraTargetX=cameraTargetX;
            impact::saveSnapshot(path,saved.info,saved.particles);
        }else impact::saveSnapshot(path,snapshotInfo(yaw,pitch,zoom,view),
            std::span<const impact::Particle>(static_cast<const impact::Particle*>(particles.map),params.count));
    }
    impact::SnapshotInfo restoreRun(const impact::SavedSnapshot& saved){
        const auto& info=saved.info;
        if(!device)throw std::runtime_error("Vulkan is not ready");
        check(vkDeviceWaitIdle(device),"wait restore");
        loadEos();
        impact::SpatialState state{};state.stepData[0]=info.time;
        std::copy_n(info.baseline,4,state.baseline);std::copy_n(info.diagnostics,4,state.diagnostics);std::copy_n(info.diagnosticMeta,4,state.diagnosticMeta);
        state.radiation[0]=info.escapedEnergy;state.radiation[3]=info.escapedCorrection;
        state.encounter[1]=std::bit_cast<uint32_t>(info.lastContactTime);state.encounter[2]=std::bit_cast<uint32_t>(info.encounterTime);state.encounter[3]=info.encounterCount;
        impact::ApproachForecast forecast;
        if(info.time==0.f){ensureProfiles(info.params);forecast=impact::predictApproach(saved.particles,earthProfile.radius,theiaProfile.radius);}
        installParticles(saved.particles,state);setPreview(forecast);
        cameraTargetX=info.cameraTargetX;
        pristineApproach=false;params=info.params;h=info.h;time=info.time;contactMph=info.contactMph;running=false;frameSerial=0;error.clear();resetMeasurement();
        readDiagnostics(state);return info;
    }
    impact::SnapshotInfo openRun(const std::filesystem::path& path){
        auto saved=impact::loadSnapshot(path);auto info=restoreRun(saved);
        replay.reset(info.encounterCount);lastCapture=-1;lastCapturedEncounter=info.encounterCount;return info;
    }
    float seekReplay(float requested){
        auto pair=replay.bracket(requested);
        if(!pair.a||!pair.b)throw std::runtime_error("No replay has been recorded yet");
        // Moving within the currently bound bracket changes just the draw
        // push constant. No wait, mapped write, decompression or rebind.
        if(replaying&&aFrame==pair.a&&((pair.a==pair.b&&!replayPairDistinct)||(pair.a!=pair.b&&replayPairDistinct&&bFrame==pair.b))){
            replayBlend=pair.blend;replayTime=std::lerp(pair.a->info.time,pair.b->info.time,pair.blend);return replayTime;
        }
        check(vkDeviceWaitIdle(device),"wait seek");
        if(!replayA.b||!replayB.b){
            Buffer a{},b{};
            try{
                a=makeBuffer(params.count*sizeof(impact::Particle),VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,true);
                b=makeBuffer(params.count*sizeof(impact::Particle),VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,true);
            }catch(...){destroyBuffer(a);destroyBuffer(b);throw;}
            replayA=a;replayB=b;
        }
        // Reuse an endpoint when advancing across a bracket. Decode all
        // missing endpoints before modifying either mapped picture buffer.
        bool swapEndpoints=(bFrame==pair.a||aFrame==pair.b)&&pair.a!=pair.b&&aFrame!=pair.a;
        auto oldA=swapEndpoints?bFrame:aFrame,oldB=swapEndpoints?aFrame:bFrame;
        std::optional<impact::SavedSnapshot> decodedA,decodedB;
        if(oldA!=pair.a)decodedA=impact::ReplayRing::unpack(*pair.a);
        if(pair.a!=pair.b&&oldB!=pair.b)decodedB=impact::ReplayRing::unpack(*pair.b);
        if((decodedA&&decodedA->particles.size()!=params.count)||(decodedB&&decodedB->particles.size()!=params.count))
            throw std::runtime_error("Replay particle count mismatch");
        if(swapEndpoints){std::swap(replayA,replayB);std::swap(aFrame,bFrame);}
        if(decodedA)std::memcpy(replayA.map,decodedA->particles.data(),decodedA->particles.size()*sizeof(impact::Particle));
        if(decodedB)std::memcpy(replayB.map,decodedB->particles.data(),decodedB->particles.size()*sizeof(impact::Particle));
        aFrame=pair.a;
        if(pair.a!=pair.b)bFrame=pair.b;
        bindPicture(replayA,pair.a==pair.b?replayA:replayB,params.count);
        replaying=true;replayPairDistinct=pair.a!=pair.b;replayBlend=pair.blend;replayTime=std::lerp(pair.a->info.time,pair.b->info.time,pair.blend);
        return replayTime;
    }
    void exitReplay(){
        if(!replaying)return;
        check(vkDeviceWaitIdle(device),"wait replay exit");
        bindPicture(particles,particles,params.count);
        releaseReplayPicture();
    }
    float branchReplay(){
        if(!replaying||!selectedFrame())throw std::runtime_error("No replay frame selected");
        auto saved=impact::ReplayRing::unpack(*selectedFrame());
        restoreRun(saved);
        replay.truncateAfter(saved.info.time);lastCapturedEncounter=saved.info.encounterCount;lastCapture=replay.range().count&&replay.range().last==saved.info.time?saved.info.time:-1.f;
        return time;
    }
    void destroySwap(){
        if(!device)return;vkDeviceWaitIdle(device);
        for(auto pipeline:{graphics,surfaceParticles,surfaceVapor,surfaceComposite,previewPipe})if(pipeline)vkDestroyPipeline(device,pipeline,nullptr);
        graphics=surfaceParticles=surfaceVapor=surfaceComposite=previewPipe=VK_NULL_HANDLE;
        if(surfacePL)vkDestroyPipelineLayout(device,surfacePL,nullptr);surfacePL=VK_NULL_HANDLE;
        if(surfacePool)vkDestroyDescriptorPool(device,surfacePool,nullptr);surfacePool=VK_NULL_HANDLE;surfaceSet=VK_NULL_HANDLE;
        if(surfaceLayout)vkDestroyDescriptorSetLayout(device,surfaceLayout,nullptr);surfaceLayout=VK_NULL_HANDLE;
        if(surfaceSampler)vkDestroySampler(device,surfaceSampler,nullptr);surfaceSampler=VK_NULL_HANDLE;
        if(surfaceView)vkDestroyImageView(device,surfaceView,nullptr);surfaceView=VK_NULL_HANDLE;
        if(surfaceColor)vkDestroyImage(device,surfaceColor,nullptr);surfaceColor=VK_NULL_HANDLE;
        if(surfaceMemory)vkFreeMemory(device,surfaceMemory,nullptr);surfaceMemory=VK_NULL_HANDLE;
        surfaceReady=depthRead=false;
        if(depthView)vkDestroyImageView(device,depthView,nullptr);depthView=VK_NULL_HANDLE;
        if(depth)vkDestroyImage(device,depth,nullptr);depth=VK_NULL_HANDLE;
        if(depthMem)vkFreeMemory(device,depthMem,nullptr);depthMem=VK_NULL_HANDLE;
        for(auto v:views)vkDestroyImageView(device,v,nullptr);views.clear();images.clear();
        if(swap)vkDestroySwapchainKHR(device,swap,nullptr);swap=VK_NULL_HANDLE;depthReady=false;
    }
    void createSwap(){
        destroySwap();
        VkSurfaceCapabilitiesKHR cap;check(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(phys,surface,&cap),"surface capabilities");
        if(cap.currentExtent.width!=UINT32_MAX)extent=cap.currentExtent;
        else extent={std::clamp(uint32_t(std::max(ANativeWindow_getWidth(window),1)),cap.minImageExtent.width,cap.maxImageExtent.width),std::clamp(uint32_t(std::max(ANativeWindow_getHeight(window),1)),cap.minImageExtent.height,cap.maxImageExtent.height)};
        if(!extent.width||!extent.height)return;
        uint32_t n=0;check(vkGetPhysicalDeviceSurfaceFormatsKHR(phys,surface,&n,nullptr),"surface formats");if(!n)throw std::runtime_error("No surface format");
        std::vector<VkSurfaceFormatKHR> fs(n);check(vkGetPhysicalDeviceSurfaceFormatsKHR(phys,surface,&n,fs.data()),"surface formats");
        auto f=fs[0];for(auto e:fs)if(e.format==VK_FORMAT_R8G8B8A8_UNORM||e.format==VK_FORMAT_B8G8R8A8_UNORM){f=e;break;}
        if(f.format==VK_FORMAT_UNDEFINED)f.format=VK_FORMAT_R8G8B8A8_UNORM;format=f.format;
        VkSwapchainCreateInfoKHR sc{VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};sc.surface=surface;sc.minImageCount=cap.minImageCount+1;if(cap.maxImageCount)sc.minImageCount=std::min(sc.minImageCount,cap.maxImageCount);
        sc.imageFormat=format;sc.imageColorSpace=f.colorSpace;sc.imageExtent=extent;sc.imageArrayLayers=1;sc.imageUsage=VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;sc.imageSharingMode=VK_SHARING_MODE_EXCLUSIVE;
        sc.preTransform=cap.currentTransform;sc.compositeAlpha=VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
        if(!(cap.supportedCompositeAlpha&sc.compositeAlpha))sc.compositeAlpha=VkCompositeAlphaFlagBitsKHR(cap.supportedCompositeAlpha&(~cap.supportedCompositeAlpha+1));
        sc.presentMode=VK_PRESENT_MODE_FIFO_KHR;sc.clipped=VK_TRUE;
        check(vkCreateSwapchainKHR(device,&sc,nullptr,&swap),"swapchain");check(vkGetSwapchainImagesKHR(device,swap,&n,nullptr),"swap images");images.resize(n);check(vkGetSwapchainImagesKHR(device,swap,&n,images.data()),"swap images");
        for(auto im:images){VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};vi.image=im;vi.viewType=VK_IMAGE_VIEW_TYPE_2D;vi.format=format;vi.subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1};VkImageView v;check(vkCreateImageView(device,&vi,nullptr,&v),"color view");views.push_back(v);}
        VkFormatProperties fp;vkGetPhysicalDeviceFormatProperties(phys,VK_FORMAT_D32_SFLOAT,&fp);if(!(fp.optimalTilingFeatures&VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT))throw std::runtime_error("D32 depth unsupported");
        VkImageCreateInfo di{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};di.imageType=VK_IMAGE_TYPE_2D;di.format=VK_FORMAT_D32_SFLOAT;di.extent={extent.width,extent.height,1};di.mipLevels=1;di.arrayLayers=1;di.samples=VK_SAMPLE_COUNT_1_BIT;di.tiling=VK_IMAGE_TILING_OPTIMAL;di.usage=VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
        VkFormatProperties colorProps{};vkGetPhysicalDeviceFormatProperties(phys,surfaceFormat,&colorProps);
        const bool smooth=(fp.optimalTilingFeatures&VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT)&&
            (colorProps.optimalTilingFeatures&(VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT|VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT))==(VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT|VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT);
        if(smooth)di.usage|=VK_IMAGE_USAGE_SAMPLED_BIT;
        di.initialLayout=VK_IMAGE_LAYOUT_UNDEFINED;
        check(vkCreateImage(device,&di,nullptr,&depth),"depth image");VkMemoryRequirements mr;vkGetImageMemoryRequirements(device,depth,&mr);VkMemoryAllocateInfo mi{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};mi.allocationSize=mr.size;mi.memoryTypeIndex=memoryType(mr.memoryTypeBits,VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        check(vkAllocateMemory(device,&mi,nullptr,&depthMem),"depth memory");check(vkBindImageMemory(device,depth,depthMem,0),"bind depth");
        VkImageViewCreateInfo dv{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};dv.image=depth;dv.viewType=VK_IMAGE_VIEW_TYPE_2D;dv.format=VK_FORMAT_D32_SFLOAT;dv.subresourceRange={VK_IMAGE_ASPECT_DEPTH_BIT,0,1,0,1};check(vkCreateImageView(device,&dv,nullptr,&depthView),"depth image view");
        graphics=createGraphics(format,layout,false);previewPipe=createGraphics(format,previewPL,true,true);
        if(smooth)createSurfacePass();
        else __android_log_print(ANDROID_LOG_WARN,"Theia","Surface rendering unavailable: required sampled format unsupported");
        swapDirty=false;
    }
    VkPipeline createGraphics(VkFormat target,VkPipelineLayout pipelineLayout,bool composite,bool overlay=false,bool vapor=false){
        VkShaderModule vs=shader(overlay?"preview.vert":composite?"surface.vert":"particle.vert"),fs=shader(overlay?"preview.frag":composite?"surface.frag":"particle.frag");
        VkPipelineShaderStageCreateInfo stages[2]={{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,nullptr,0,VK_SHADER_STAGE_VERTEX_BIT,vs,"main",nullptr},{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,nullptr,0,VK_SHADER_STAGE_FRAGMENT_BIT,fs,"main",nullptr}};
        VkPipelineVertexInputStateCreateInfo vert{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
        VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};ia.topology=VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        VkPipelineViewportStateCreateInfo viewport{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};viewport.viewportCount=1;viewport.scissorCount=1;
        VkPipelineRasterizationStateCreateInfo ras{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};ras.polygonMode=VK_POLYGON_MODE_FILL;ras.cullMode=VK_CULL_MODE_NONE;ras.frontFace=VK_FRONT_FACE_COUNTER_CLOCKWISE;ras.lineWidth=1.f;
        VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};ms.rasterizationSamples=VK_SAMPLE_COUNT_1_BIT;
        VkPipelineDepthStencilStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};ds.depthTestEnable=!composite;ds.depthWriteEnable=!composite&&!vapor;ds.depthCompareOp=VK_COMPARE_OP_LESS;
        VkPipelineColorBlendAttachmentState cb{};cb.colorWriteMask=vapor?0x7:0xf;if(vapor){cb.blendEnable=VK_TRUE;cb.srcColorBlendFactor=cb.dstColorBlendFactor=VK_BLEND_FACTOR_ONE;cb.colorBlendOp=VK_BLEND_OP_ADD;}VkPipelineColorBlendStateCreateInfo blend{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};blend.attachmentCount=1;blend.pAttachments=&cb;
        VkDynamicState states[]={VK_DYNAMIC_STATE_VIEWPORT,VK_DYNAMIC_STATE_SCISSOR};VkPipelineDynamicStateCreateInfo dyn{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};dyn.dynamicStateCount=2;dyn.pDynamicStates=states;
        VkPipelineRenderingCreateInfo rendering{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};rendering.colorAttachmentCount=1;rendering.pColorAttachmentFormats=&target;rendering.depthAttachmentFormat=composite?VK_FORMAT_UNDEFINED:VK_FORMAT_D32_SFLOAT;
        VkGraphicsPipelineCreateInfo ci{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};ci.pNext=&rendering;ci.stageCount=2;ci.pStages=stages;ci.pVertexInputState=&vert;ci.pInputAssemblyState=&ia;ci.pViewportState=&viewport;ci.pRasterizationState=&ras;ci.pMultisampleState=&ms;ci.pDepthStencilState=&ds;ci.pColorBlendState=&blend;ci.pDynamicState=&dyn;ci.layout=pipelineLayout;
        VkPipeline result=VK_NULL_HANDLE;VkResult rr=vkCreateGraphicsPipelines(device,VK_NULL_HANDLE,1,&ci,nullptr,&result);vkDestroyShaderModule(device,vs,nullptr);vkDestroyShaderModule(device,fs,nullptr);check(rr,"graphics pipeline");return result;
    }
    void createSurfacePass(){
        VkImageCreateInfo im{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};im.imageType=VK_IMAGE_TYPE_2D;im.format=surfaceFormat;im.extent={extent.width,extent.height,1};im.mipLevels=1;im.arrayLayers=1;im.samples=VK_SAMPLE_COUNT_1_BIT;im.tiling=VK_IMAGE_TILING_OPTIMAL;im.usage=VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT|VK_IMAGE_USAGE_SAMPLED_BIT;im.initialLayout=VK_IMAGE_LAYOUT_UNDEFINED;
        check(vkCreateImage(device,&im,nullptr,&surfaceColor),"surface data image");
        VkMemoryRequirements mr;vkGetImageMemoryRequirements(device,surfaceColor,&mr);VkMemoryAllocateInfo ma{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};ma.allocationSize=mr.size;ma.memoryTypeIndex=memoryType(mr.memoryTypeBits,VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        check(vkAllocateMemory(device,&ma,nullptr,&surfaceMemory),"surface data memory");check(vkBindImageMemory(device,surfaceColor,surfaceMemory,0),"surface data bind");
        VkImageViewCreateInfo iv{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};iv.image=surfaceColor;iv.viewType=VK_IMAGE_VIEW_TYPE_2D;iv.format=surfaceFormat;iv.subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1};check(vkCreateImageView(device,&iv,nullptr,&surfaceView),"surface data view");
        VkSamplerCreateInfo sampler{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};sampler.magFilter=sampler.minFilter=VK_FILTER_NEAREST;sampler.mipmapMode=VK_SAMPLER_MIPMAP_MODE_NEAREST;sampler.addressModeU=sampler.addressModeV=sampler.addressModeW=VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;check(vkCreateSampler(device,&sampler,nullptr,&surfaceSampler),"surface sampler");
        VkDescriptorSetLayoutBinding bindings[2]={{0,VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,1,VK_SHADER_STAGE_FRAGMENT_BIT,nullptr},{1,VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,1,VK_SHADER_STAGE_FRAGMENT_BIT,nullptr}};
        VkDescriptorSetLayoutCreateInfo sl{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};sl.bindingCount=2;sl.pBindings=bindings;check(vkCreateDescriptorSetLayout(device,&sl,nullptr,&surfaceLayout),"surface layout");
        VkDescriptorPoolSize poolSize{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,2};VkDescriptorPoolCreateInfo pi{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};pi.maxSets=1;pi.poolSizeCount=1;pi.pPoolSizes=&poolSize;check(vkCreateDescriptorPool(device,&pi,nullptr,&surfacePool),"surface pool");
        VkDescriptorSetAllocateInfo sa{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};sa.descriptorPool=surfacePool;sa.descriptorSetCount=1;sa.pSetLayouts=&surfaceLayout;check(vkAllocateDescriptorSets(device,&sa,&surfaceSet),"surface set");
        VkDescriptorImageInfo infos[2]={{surfaceSampler,surfaceView,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},{surfaceSampler,depthView,VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL}};VkWriteDescriptorSet writes[2]{};
        for(uint32_t n=0;n<2;n++){writes[n].sType=VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;writes[n].dstSet=surfaceSet;writes[n].dstBinding=n;writes[n].descriptorCount=1;writes[n].descriptorType=VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;writes[n].pImageInfo=&infos[n];}
        vkUpdateDescriptorSets(device,2,writes,0,nullptr);
        VkPushConstantRange pc{VK_SHADER_STAGE_FRAGMENT_BIT,0,32};VkPipelineLayoutCreateInfo pl{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};pl.setLayoutCount=1;pl.pSetLayouts=&surfaceLayout;pl.pushConstantRangeCount=1;pl.pPushConstantRanges=&pc;check(vkCreatePipelineLayout(device,&pl,nullptr,&surfacePL),"surface pipeline layout");
        surfaceParticles=createGraphics(surfaceFormat,layout,false);surfaceComposite=createGraphics(format,surfacePL,true);
        VkFormatProperties features{};vkGetPhysicalDeviceFormatProperties(phys,surfaceFormat,&features);
        if(features.optimalTilingFeatures&VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BLEND_BIT)surfaceVapor=createGraphics(surfaceFormat,layout,false,false,true);
    }
    void attach(ANativeWindow* w){
        detach();if(!instance)createInstance();createSurface(w);
        if(!device)createDevice();
        VkBool32 supported=VK_FALSE;vkGetPhysicalDeviceSurfaceSupportKHR(phys,family,surface,&supported);if(!supported)throw std::runtime_error("GPU no longer supports surface");
        createSwap();
    }
    void detach(){
        destroySwap();if(surface)vkDestroySurfaceKHR(instance,surface,nullptr);surface=VK_NULL_HANDLE;
        if(window)ANativeWindow_release(window);window=nullptr;
    }
    void shutdown(){
        detach();if(device){
            releaseSpatialBuffers();releaseReplayPicture();eos.reset();destroyBuffer(materialBuffer);destroyBuffer(particles);destroyBuffer(forces);
            if(previewPL)vkDestroyPipelineLayout(device,previewPL,nullptr);
            if(previewPool)vkDestroyDescriptorPool(device,previewPool,nullptr);
            if(previewLayout)vkDestroyDescriptorSetLayout(device,previewLayout,nullptr);
            destroyBuffer(previewLines);
            if(spatial)vkDestroyPipeline(device,spatial,nullptr);
            if(spatialPL)vkDestroyPipelineLayout(device,spatialPL,nullptr);
            if(spatialPool)vkDestroyDescriptorPool(device,spatialPool,nullptr);
            if(spatialLayout)vkDestroyDescriptorSetLayout(device,spatialLayout,nullptr);
            if(layout)vkDestroyPipelineLayout(device,layout,nullptr);
            if(setPool)vkDestroyDescriptorPool(device,setPool,nullptr);
            if(setLayout)vkDestroyDescriptorSetLayout(device,setLayout,nullptr);
            if(fence)vkDestroyFence(device,fence,nullptr);if(acquired)vkDestroySemaphore(device,acquired,nullptr);if(rendered)vkDestroySemaphore(device,rendered,nullptr);
            if(timestampPool)vkDestroyQueryPool(device,timestampPool,nullptr);timestampPool=VK_NULL_HANDLE;
            if(cmdPool)vkDestroyCommandPool(device,cmdPool,nullptr);
            vkDestroyDevice(device,nullptr);
        }
        if(instance)vkDestroyInstance(instance,nullptr);device=VK_NULL_HANDLE;instance=VK_NULL_HANDLE;
    }
    void memBarrier(VkPipelineStageFlags2 from,VkAccessFlags2 accessFrom,VkPipelineStageFlags2 to,VkAccessFlags2 accessTo){
        VkMemoryBarrier2 b{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};b.srcStageMask=from;b.srcAccessMask=accessFrom;b.dstStageMask=to;b.dstAccessMask=accessTo;VkDependencyInfo di{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};di.memoryBarrierCount=1;di.pMemoryBarriers=&b;cmdPipelineBarrier2(cmd,&di);
    }
    void imageBarrier(VkImage img,VkImageAspectFlags aspect,VkImageLayout from,VkImageLayout to,VkPipelineStageFlags2 src,VkAccessFlags2 sa,VkPipelineStageFlags2 dst,VkAccessFlags2 da){
        VkImageMemoryBarrier2 b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};b.srcStageMask=src;b.srcAccessMask=sa;b.dstStageMask=dst;b.dstAccessMask=da;b.oldLayout=from;b.newLayout=to;b.srcQueueFamilyIndex=b.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;b.image=img;b.subresourceRange={aspect,0,1,0,1};VkDependencyInfo di{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};di.imageMemoryBarrierCount=1;di.pImageMemoryBarriers=&b;cmdPipelineBarrier2(cmd,&di);
    }
    void scalableStep(){
        vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,spatial);
        vkCmdBindDescriptorSets(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,spatialPL,0,1,&spatialSet,0,nullptr);
        auto dispatch=[&](uint32_t stage,uint32_t gx,uint32_t shift,uint32_t level){
            // Shared radius scales with the particle resolution; the solver
            // may reduce it further to satisfy the neighbor budget.
            const impact::SpatialPush pc{params.count,impact::blocks(params.count),stage,shift,level,.4f,h*.20f,h};
            vkCmdPushConstants(cmd,spatialPL,VK_SHADER_STAGE_COMPUTE_BIT,0,sizeof(pc),&pc);
            vkCmdDispatch(cmd,gx,1,1);
            memBarrier(VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,VK_ACCESS_2_SHADER_WRITE_BIT,
                VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT|VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT,VK_ACCESS_2_SHADER_READ_BIT|VK_ACCESS_2_SHADER_WRITE_BIT);
            markTiming(stage);
        };
        impact::spatialStep(params.count,dispatch,true);
        memBarrier(VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,VK_ACCESS_2_SHADER_WRITE_BIT,VK_PIPELINE_STAGE_2_HOST_BIT,VK_ACCESS_2_HOST_READ_BIT);
    }
    float draw(bool active,float yaw,float pitch,float zoom,int view,int thermal){
        if(!surface||!device)return replaying?replayTime:time;
        if(swapDirty||!swap)createSwap();
        if(!swap)return replaying?replayTime:time;
        check(vkWaitForFences(device,1,&fence,VK_TRUE,UINT64_MAX),"frame fence");
        if(lastCapture<0)capture(yaw,pitch,zoom,uint32_t(view));
        uint32_t i;VkResult rr=vkAcquireNextImageKHR(device,swap,100000000ull,acquired,VK_NULL_HANDLE,&i);
        if(rr==VK_TIMEOUT||rr==VK_NOT_READY)return replaying?replayTime:time;
        if(rr==VK_ERROR_OUT_OF_DATE_KHR){swapDirty=true;return replaying?replayTime:time;}
        if(rr!=VK_SUCCESS&&rr!=VK_SUBOPTIMAL_KHR)check(rr,"acquire");
        check(vkResetFences(device,1,&fence),"reset fence");check(vkResetCommandBuffer(cmd,0),"reset command");
        VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};bi.flags=VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;check(vkBeginCommandBuffer(cmd,&bi),"begin frame");
        const bool solving=active&&!replaying&&thermal<4;
        beginTiming(solving?(acceptedSteps+refusedSteps<64||(frameSerial&15u)==0u):(frameSerial%60u==0u));
        hottest=std::max(hottest,thermal);
        memBarrier(VK_PIPELINE_STAGE_2_HOST_BIT|VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,VK_ACCESS_2_HOST_WRITE_BIT|VK_ACCESS_2_SHADER_WRITE_BIT,
                   VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT|VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT,VK_ACCESS_2_SHADER_READ_BIT|VK_ACCESS_2_SHADER_WRITE_BIT);
        // Serious thermal state pauses rather than guessing the temperature.
        bool updatedSpatial=false;
        ++frameSerial;
        if(active&&!replaying&&thermal<4){
            pristineApproach=false;
            // One adaptive step per render, dropping cadence at serious thermal status.
            if(thermal<3||(frameSerial&1u)==0u){scalableStep();updatedSpatial=true;}
        }
        imageBarrier(images[i],VK_IMAGE_ASPECT_COLOR_BIT,VK_IMAGE_LAYOUT_UNDEFINED,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,VK_PIPELINE_STAGE_2_NONE,0,VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
        const bool smooth=(view&7)==0&&surfaceComposite;
        constexpr auto D=VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT|VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT;
        constexpr auto F=VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,C=VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
        imageBarrier(depth,VK_IMAGE_ASPECT_DEPTH_BIT,depthReady?(depthRead?VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL:VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL):VK_IMAGE_LAYOUT_UNDEFINED,VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
            depthReady?(depthRead?F:D):VK_PIPELINE_STAGE_2_NONE,depthReady?(depthRead?VK_ACCESS_2_SHADER_SAMPLED_READ_BIT:VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT):0,D,VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT|VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT);depthReady=true;depthRead=false;
        if(smooth)imageBarrier(surfaceColor,VK_IMAGE_ASPECT_COLOR_BIT,surfaceReady?VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL:VK_IMAGE_LAYOUT_UNDEFINED,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,surfaceReady?F:VK_PIPELINE_STAGE_2_NONE,surfaceReady?VK_ACCESS_2_SHADER_SAMPLED_READ_BIT:0,C,VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
        VkRenderingAttachmentInfo color{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};color.imageView=smooth?surfaceView:views[i];color.imageLayout=VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;color.loadOp=VK_ATTACHMENT_LOAD_OP_CLEAR;color.storeOp=VK_ATTACHMENT_STORE_OP_STORE;color.clearValue.color={{0,0,0,0}};
        VkRenderingAttachmentInfo dep{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};dep.imageView=depthView;dep.imageLayout=VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;dep.loadOp=VK_ATTACHMENT_LOAD_OP_CLEAR;dep.storeOp=smooth?VK_ATTACHMENT_STORE_OP_STORE:VK_ATTACHMENT_STORE_OP_DONT_CARE;dep.clearValue.depthStencil={1.f,0};
        VkRenderingInfo ri{VK_STRUCTURE_TYPE_RENDERING_INFO};ri.renderArea={{0,0},extent};ri.layerCount=1;ri.colorAttachmentCount=1;ri.pColorAttachments=&color;ri.pDepthAttachment=&dep;cmdBeginRendering(cmd,&ri);
        VkViewport vp{0,0,float(extent.width),float(extent.height),0,1};VkRect2D rect{{0,0},extent};vkCmdSetViewport(cmd,0,1,&vp);vkCmdSetScissor(cmd,0,1,&rect);
        vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,smooth?surfaceParticles:graphics);vkCmdBindDescriptorSets(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,layout,0,1,&set,0,nullptr);
        DrawPush dp{yaw,pitch,zoom,float(extent.width)/float(extent.height),.8f*h,float(view),replaying?replayBlend:0.f,smooth?1.f:0.f,replaying?replayTime:time,replaying?1.f:0.f};
        dp.targetX=cameraTargetX;lastPicture=dp;
        if(smooth&&surfaceVapor)dp.reserved0=1.f;
        vkCmdPushConstants(cmd,layout,VK_SHADER_STAGE_COMPUTE_BIT|VK_SHADER_STAGE_VERTEX_BIT,0,sizeof(dp),&dp);vkCmdDraw(cmd,6,params.count,0,0);cmdEndRendering(cmd);
        if(smooth){
            if(surfaceVapor){
                imageBarrier(surfaceColor,VK_IMAGE_ASPECT_COLOR_BIT,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,C,VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,C,VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT|VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
                imageBarrier(depth,VK_IMAGE_ASPECT_DEPTH_BIT,VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,D,VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,D,VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT|VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT);
                color.loadOp=dep.loadOp=VK_ATTACHMENT_LOAD_OP_LOAD;cmdBeginRendering(cmd,&ri);
                vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,surfaceVapor);dp.reserved0=2.f;
                vkCmdPushConstants(cmd,layout,VK_SHADER_STAGE_COMPUTE_BIT|VK_SHADER_STAGE_VERTEX_BIT,0,sizeof(dp),&dp);vkCmdDraw(cmd,6,params.count,0,0);cmdEndRendering(cmd);
                color.loadOp=VK_ATTACHMENT_LOAD_OP_CLEAR;
            }
            imageBarrier(surfaceColor,VK_IMAGE_ASPECT_COLOR_BIT,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,C,VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,F,VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
            imageBarrier(depth,VK_IMAGE_ASPECT_DEPTH_BIT,VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL,D,VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,F,VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
            surfaceReady=depthRead=true;
            color.imageView=views[i];ri.pDepthAttachment=nullptr;cmdBeginRendering(cmd,&ri);
            vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,surfaceComposite);vkCmdBindDescriptorSets(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,surfacePL,0,1,&surfaceSet,0,nullptr);
            vkCmdPushConstants(cmd,surfacePL,VK_SHADER_STAGE_FRAGMENT_BIT,0,32,&dp);vkCmdDraw(cmd,3,1,0,0);cmdEndRendering(cmd);
        }
        if(!active&&!replaying&&time==0.f&&previewCount){
            imageBarrier(images[i],VK_IMAGE_ASPECT_COLOR_BIT,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,C,VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,C,VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT|VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
            color.imageView=views[i];color.loadOp=VK_ATTACHMENT_LOAD_OP_LOAD;ri.pDepthAttachment=nullptr;cmdBeginRendering(cmd,&ri);
            vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,previewPipe);vkCmdBindDescriptorSets(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,previewPL,0,1,&previewSet,0,nullptr);
            DrawPush guide{yaw,pitch,zoom,float(extent.width)/float(extent.height),float(extent.width),float(extent.height),cameraTargetX,0.f};
            vkCmdPushConstants(cmd,previewPL,VK_SHADER_STAGE_VERTEX_BIT,0,32,&guide);vkCmdDraw(cmd,6,previewCount,0,0);cmdEndRendering(cmd);
        }
        imageBarrier(images[i],VK_IMAGE_ASPECT_COLOR_BIT,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,VK_PIPELINE_STAGE_2_NONE,0);
        markTiming(impact::GpuTiming::draw);check(vkEndCommandBuffer(cmd),"end frame");
        VkPipelineStageFlags wait=VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};submit.waitSemaphoreCount=1;submit.pWaitSemaphores=&acquired;submit.pWaitDstStageMask=&wait;submit.commandBufferCount=1;submit.pCommandBuffers=&cmd;submit.signalSemaphoreCount=1;submit.pSignalSemaphores=&rendered;
        check(vkQueueSubmit(queue,1,&submit,fence),"submit frame");
        VkPresentInfoKHR present{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};present.waitSemaphoreCount=1;present.pWaitSemaphores=&rendered;present.swapchainCount=1;present.pSwapchains=&swap;present.pImageIndices=&i;
        rr=vkQueuePresentKHR(queue,&present);if(rr==VK_ERROR_OUT_OF_DATE_KHR||rr==VK_SUBOPTIMAL_KHR)swapDirty=true;else check(rr,"present");
        // One frame in flight for the first verification build; present semaphore reuse is safe.
        check(vkQueueWaitIdle(queue),"wait presentation");
        finishTiming(updatedSpatial);
        if(updatedSpatial){
            impact::SpatialState state{};std::memcpy(&state,spatialBuffers[5].map,sizeof(state));
            time=state.stepData[0];
            worstNeighbors=std::max(worstNeighbors,uint32_t(state.stepData[3]));
            lastDt=state.stepData[1];lastInterfaceFallback=state.status[3];
            if(state.control[0]==0u){++acceptedSteps;readDiagnostics(state);}else ++refusedSteps;
            if(state.control[0]!=0u)error=(state.control[0]&2u)?"Neighbor budget exceeded; last complete state preserved":((state.control[3]&32u)?"Material state outside EOS; last complete state preserved":"Numerical step refused; last complete state preserved");else error.clear();
        }
        capture(yaw,pitch,zoom,uint32_t(view));
        return replaying?replayTime:time;
    }
};
Engine* get(jlong p){return reinterpret_cast<Engine*>(p);}
void fail(JNIEnv* env,const std::exception& e){__android_log_print(ANDROID_LOG_ERROR,"Theia","%s",e.what());jclass cls=env->FindClass("java/lang/IllegalStateException");env->ThrowNew(cls,e.what());}
}
extern "C" JNIEXPORT jlong JNICALL Java_com_issisx_theiadot_Native_create(JNIEnv* env,jobject,jobject a){try{return reinterpret_cast<jlong>(new Engine(AAssetManager_fromJava(env,a)));}catch(const std::exception& e){fail(env,e);return 0;}}
extern "C" JNIEXPORT void JNICALL Java_com_issisx_theiadot_Native_attach(JNIEnv* env,jobject,jlong p,jobject s){try{get(p)->attach(ANativeWindow_fromSurface(env,s));}catch(const std::exception& e){fail(env,e);}}
extern "C" JNIEXPORT void JNICALL Java_com_issisx_theiadot_Native_detach(JNIEnv*,jobject,jlong p){if(p)get(p)->detach();}
extern "C" JNIEXPORT void JNICALL Java_com_issisx_theiadot_Native_destroy(JNIEnv*,jobject,jlong p){delete get(p);}
extern "C" JNIEXPORT void JNICALL Java_com_issisx_theiadot_Native_reset(JNIEnv* env,jobject,jlong p,jint n,jfloat angle,jfloat speed,jfloat ratio,jfloat core,jint seed,jfloat spin){try{get(p)->reset({uint32_t(n),angle,speed,ratio,core,uint32_t(seed),spin});}catch(const std::exception& e){fail(env,e);}}
extern "C" JNIEXPORT jfloat JNICALL Java_com_issisx_theiadot_Native_recommendedZoom(JNIEnv*,jobject,jlong p){return get(p)->approachFrame.distance;}
extern "C" JNIEXPORT jfloat JNICALL Java_com_issisx_theiadot_Native_frame(JNIEnv* env,jobject,jlong p,jboolean run,jfloat yaw,jfloat pitch,jfloat zoom,jint view,jint heat){try{return get(p)->draw(run,yaw,pitch,zoom,view,heat);}catch(const std::exception& e){fail(env,e);return 0;}}

extern "C" JNIEXPORT jstring JNICALL Java_com_issisx_theiadot_Native_frameError(JNIEnv* env,jobject,jlong p){auto* e=get(p);auto& error=e->error;return e->replaying||error.empty()?nullptr:env->NewStringUTF(error.c_str());}

extern "C" JNIEXPORT jfloatArray JNICALL Java_com_issisx_theiadot_Native_clumpMarkers(JNIEnv* env,jobject,jlong p){
    try{auto data=get(p)->clumpMarkers();auto a=env->NewFloatArray(jsize(data.size()));if(a&&!data.empty())env->SetFloatArrayRegion(a,0,jsize(data.size()),data.data());return a;}
    catch(const std::exception&){return env->NewFloatArray(0);}
}
extern "C" JNIEXPORT jstring JNICALL Java_com_issisx_theiadot_Native_clumpReport(JNIEnv* env,jobject,jlong p){
    try {auto s=get(p)->clumpReport();return env->NewStringUTF(s.c_str());}catch(const std::exception&){return env->NewStringUTF("Clump analysis unavailable.");}
}
extern "C" JNIEXPORT jstring JNICALL Java_com_issisx_theiadot_Native_diagnosticReport(JNIEnv* env,jobject,jlong p){
    try {auto s=get(p)->diagnostic();return env->NewStringUTF(s.c_str());}catch(const std::exception& e){fail(env,e);return nullptr;}
}
extern "C" JNIEXPORT jfloatArray JNICALL Java_com_issisx_theiadot_Native_forecast(JNIEnv* env,jobject,jlong p){
    auto* e=get(p);const jfloat values[2]={e->forecastMinutes,e->forecastMiles};auto out=env->NewFloatArray(2);if(out)env->SetFloatArrayRegion(out,0,2,values);return out;
}
extern "C" JNIEXPORT jfloat JNICALL Java_com_issisx_theiadot_Native_contactMph(JNIEnv*,jobject,jlong p){return get(p)->contactMph;}

extern "C" JNIEXPORT jfloat JNICALL Java_com_issisx_theiadot_Native_energyDrift(JNIEnv*,jobject,jlong p){return get(p)->energyDrift;}
extern "C" JNIEXPORT jfloat JNICALL Java_com_issisx_theiadot_Native_angularDrift(JNIEnv*,jobject,jlong p){return get(p)->angularDrift;}

// Paths are selected only from the app's private saved-run directory.
static std::filesystem::path savedPath(JNIEnv* env,jstring value){
    if(!value)throw std::runtime_error("Missing saved run path");
    const char* chars=env->GetStringUTFChars(value,nullptr);
    if(!chars)throw std::runtime_error("Cannot read saved run path");
    std::string path(chars);env->ReleaseStringUTFChars(value,chars);return path;
}
extern "C" JNIEXPORT void JNICALL Java_com_issisx_theiadot_Native_saveRun(JNIEnv* env,jobject,jlong p,jstring path,jfloat yaw,jfloat pitch,jfloat zoom,jint view){
    try{get(p)->saveRun(savedPath(env,path),yaw,pitch,zoom,uint32_t(view));}catch(const std::exception& e){fail(env,e);}
}
extern "C" JNIEXPORT jintArray JNICALL Java_com_issisx_theiadot_Native_openRun(JNIEnv* env,jobject,jlong p,jstring path){
    try{
        auto* engine=get(p);auto i=engine->openRun(savedPath(env,path));auto bits=[](float v){return std::bit_cast<jint>(v);};
        jint values[]={jint(i.params.count),bits(i.params.angle),bits(i.params.speed),bits(i.params.massRatio),bits(i.params.core),
            std::bit_cast<jint>(i.params.seed),bits(i.params.spin),bits(i.time),bits(i.yaw),bits(i.pitch),bits(i.zoom),jint(i.view),
            bits(i.contactMph),bits(engine->energyDrift),bits(engine->angularDrift)};
        jintArray result=env->NewIntArray(15);if(result)env->SetIntArrayRegion(result,0,15,values);return result;
    }catch(const std::exception& e){fail(env,e);return nullptr;}
}

extern "C" JNIEXPORT jfloatArray JNICALL Java_com_issisx_theiadot_Native_replayInfo(JNIEnv* env,jobject,jlong p){
    auto* e=get(p);auto r=e->replay.range();jfloat values[]={r.first,r.last,e->replaying?e->replayTime:e->time,float(r.count),e->replaying?1.f:0.f,r.captureFailed?1.f:0.f};
    auto out=env->NewFloatArray(6);if(out)env->SetFloatArrayRegion(out,0,6,values);return out;
}
extern "C" JNIEXPORT jfloatArray JNICALL Java_com_issisx_theiadot_Native_replayBookmarks(JNIEnv* env,jobject,jlong p){
    try{auto b=get(p)->replay.bookmarks();auto out=env->NewFloatArray(jsize(b.size()));if(out&&!b.empty())env->SetFloatArrayRegion(out,0,jsize(b.size()),b.data());return out;}
    catch(const std::exception& e){fail(env,e);return nullptr;}
}
extern "C" JNIEXPORT jfloat JNICALL Java_com_issisx_theiadot_Native_seekReplay(JNIEnv* env,jobject,jlong p,jfloat time){
    try{return get(p)->seekReplay(time);}catch(const std::exception& e){fail(env,e);return 0;}
}
extern "C" JNIEXPORT void JNICALL Java_com_issisx_theiadot_Native_exitReplay(JNIEnv* env,jobject,jlong p){
    try{get(p)->exitReplay();}catch(const std::exception& e){fail(env,e);}
}
extern "C" JNIEXPORT jfloat JNICALL Java_com_issisx_theiadot_Native_branchReplay(JNIEnv* env,jobject,jlong p){
    try{return get(p)->branchReplay();}catch(const std::exception& e){fail(env,e);return 0;}
}
