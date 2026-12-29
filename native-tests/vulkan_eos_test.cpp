// Headless execution of the shared GPU EOS lookup.
// Software Vulkan validation is not a substitute for Adreno device testing.
#include <vulkan/vulkan.h>
#include "physics.h"
#include "eos.h"
#include <random>
#include <array>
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

struct Buf {VkBuffer buffer{};VkDeviceMemory memory{};void* data{};};
int main(int argc,char** argv){
    if(argc!=3) return 2;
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
    using namespace impact;
    std::ifstream af(argv[2],std::ios::binary|std::ios::ate);assert(af);auto tableBytes=af.tellg();
    assert(tableBytes>0&&tableBytes%4==0&&uint64_t(tableBytes)<=prop.limits.maxStorageBufferRange);
    std::vector<uint32_t> table(size_t(tableBytes)/4);af.seekg(0);af.read(reinterpret_cast<char*>(table.data()),tableBytes);assert(af);
    EosTable eos(table);
    std::vector<V4> queries;std::vector<EosState> expected;
    std::mt19937 rng(128371);
    for(uint32_t mat=0;mat<2;mat++){
        auto m=Material(mat);uint32_t off=4+6*mat,nr=table[off],nt=table[off+1],r=table[off+2],t=table[off+3];
        auto val=[&](uint32_t i){return std::bit_cast<float>(table[i]);};
        for(int k=0;k<20000;k++){
            auto i=rng()%(nr-1),j=rng()%(nt-1);
            float rho=std::lerp(val(r+i),val(r+i+1),.37f),T=std::lerp(val(t+j),val(t+j+1),.61f);
            auto a=eos.rhoTemperature(m,rho,T);
            queries.push_back({rho,T,float(mat),0});expected.push_back(a);
            auto lo=eos.rhoTemperature(m,rho,val(t+j)),hi=eos.rhoTemperature(m,rho,val(t+j+1));
            // On flat or ill-conditioned inverse intervals, temperature is
            // not a meaningful comparison. Explicitly test the floor below.
            if(hi.u-lo.u>std::max(a.u*.001f,1e-12f)){queries.push_back({rho,a.u,float(mat),1});expected.push_back(eos.rhoEnergy(m,rho,a.u));}
        }
        for(float rho:{-1.f,val(r+nr-1)*2}){queries.push_back({rho,1,float(mat),1});expected.push_back(eos.rhoEnergy(m,rho,1));}
        queries.push_back({val(r),val(t+nt-1)*2,float(mat),0});expected.push_back(eos.rhoTemperature(m,val(r),val(t+nt-1)*2));
        queries.push_back({val(r),eos.rhoTemperature(m,val(r),val(t)).u,float(mat),1});expected.push_back(eos.rhoEnergy(m,val(r),queries.back().y));
    }
    auto input=buffer(queries.size()*sizeof(V4)),output=buffer(queries.size()*sizeof(V4)),data=buffer(tableBytes);
    std::memcpy(input.data,queries.data(),queries.size()*sizeof(V4));std::memset(output.data,0xFF,queries.size()*sizeof(V4));std::memcpy(data.data,table.data(),size_t(tableBytes));
    std::array<Buf,3> buffers{input,output,data};VkDescriptorSetLayoutBinding bindings[3]{};
    for(uint32_t i=0;i<3;i++)bindings[i]={i,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,1,VK_SHADER_STAGE_COMPUTE_BIT,nullptr};
    VkDescriptorSetLayoutCreateInfo sl{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};sl.bindingCount=3;sl.pBindings=bindings;VkDescriptorSetLayout setLayout{};check(vkCreateDescriptorSetLayout(device,&sl,nullptr,&setLayout));
    VkDescriptorPoolSize ps{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,3};VkDescriptorPoolCreateInfo pd{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};pd.maxSets=1;pd.poolSizeCount=1;pd.pPoolSizes=&ps;VkDescriptorPool pool{};check(vkCreateDescriptorPool(device,&pd,nullptr,&pool));
    VkDescriptorSetAllocateInfo sa{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};sa.descriptorPool=pool;sa.descriptorSetCount=1;sa.pSetLayouts=&setLayout;VkDescriptorSet set{};check(vkAllocateDescriptorSets(device,&sa,&set));
    VkDescriptorBufferInfo infos[3]{};VkWriteDescriptorSet w[3]{};
    for(uint32_t i=0;i<3;i++){infos[i]={buffers[i].buffer,0,VK_WHOLE_SIZE};w[i].sType=VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;w[i].dstSet=set;w[i].dstBinding=i;w[i].descriptorCount=1;w[i].descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;w[i].pBufferInfo=&infos[i];}
    vkUpdateDescriptorSets(device,3,w,0,nullptr);
    VkPushConstantRange pc{VK_SHADER_STAGE_COMPUTE_BIT,0,4};VkPipelineLayoutCreateInfo li{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};li.setLayoutCount=1;li.pSetLayouts=&setLayout;li.pushConstantRangeCount=1;li.pPushConstantRanges=&pc;VkPipelineLayout layout{};check(vkCreatePipelineLayout(device,&li,nullptr,&layout));
    std::ifstream in(argv[1],std::ios::binary|std::ios::ate);assert(in);auto bytes=in.tellg();assert(bytes>0&&bytes%4==0);std::vector<uint32_t> spv(size_t(bytes)/4);in.seekg(0);in.read(reinterpret_cast<char*>(spv.data()),bytes);assert(in);
    VkShaderModuleCreateInfo sm{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};sm.codeSize=size_t(bytes);sm.pCode=spv.data();VkShaderModule shader{};check(vkCreateShaderModule(device,&sm,nullptr,&shader));
    VkComputePipelineCreateInfo cp{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};cp.layout=layout;cp.stage={VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,nullptr,0,VK_SHADER_STAGE_COMPUTE_BIT,shader,"main",nullptr};VkPipeline pipeline{};check(vkCreateComputePipelines(device,VK_NULL_HANDLE,1,&cp,nullptr,&pipeline));
    VkCommandPoolCreateInfo ci{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};ci.queueFamilyIndex=family;VkCommandPool cmdpool{};check(vkCreateCommandPool(device,&ci,nullptr,&cmdpool));
    VkCommandBufferAllocateInfo ca{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};ca.commandPool=cmdpool;ca.level=VK_COMMAND_BUFFER_LEVEL_PRIMARY;ca.commandBufferCount=1;VkCommandBuffer cmd{};check(vkAllocateCommandBuffers(device,&ca,&cmd));
    auto barrier=[&](VkPipelineStageFlags2 src,VkAccessFlags2 a,VkPipelineStageFlags2 dst,VkAccessFlags2 b){VkMemoryBarrier2 m{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};m.srcStageMask=src;m.srcAccessMask=a;m.dstStageMask=dst;m.dstAccessMask=b;VkDependencyInfo dep{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};dep.memoryBarrierCount=1;dep.pMemoryBarriers=&m;vkCmdPipelineBarrier2(cmd,&dep);};
    VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};check(vkBeginCommandBuffer(cmd,&begin));
    barrier(VK_PIPELINE_STAGE_2_HOST_BIT,VK_ACCESS_2_HOST_WRITE_BIT,VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,VK_ACCESS_2_SHADER_READ_BIT|VK_ACCESS_2_SHADER_WRITE_BIT);
    vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,pipeline);vkCmdBindDescriptorSets(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,layout,0,1,&set,0,nullptr);
    uint32_t count=uint32_t(queries.size());vkCmdPushConstants(cmd,layout,VK_SHADER_STAGE_COMPUTE_BIT,0,4,&count);vkCmdDispatch(cmd,(count+63u)/64u,1,1);
    barrier(VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,VK_ACCESS_2_SHADER_WRITE_BIT,VK_PIPELINE_STAGE_2_HOST_BIT,VK_ACCESS_2_HOST_READ_BIT);
    check(vkEndCommandBuffer(cmd));VkSubmitInfo s{VK_STRUCTURE_TYPE_SUBMIT_INFO};s.commandBufferCount=1;s.pCommandBuffers=&cmd;check(vkQueueSubmit(queue,1,&s,VK_NULL_HANDLE));check(vkQueueWaitIdle(queue));
    const auto* actual=static_cast<const V4*>(output.data);
    auto near=[](float a,float b,float floor,float tol){return std::abs(a-b)<=tol*std::max({std::abs(a),std::abs(b),floor});};
    for(size_t i=0;i<expected.size();i++){
        auto a=actual[i];auto b=expected[i];
        assert(std::isfinite(a.x)&&std::isfinite(a.y)&&std::isfinite(a.z)&&std::isfinite(a.w));
        if(!b.inRange){assert(a.w<0);continue;}
        // Floating-point inverse around phase discontinuities can amplify
        // rounding. These are numerical agreement tolerances, not EOS accuracy.
        if(!near(a.x,b.u,1e-8f,5e-5f)||!near(a.y,b.pressure,1e-6f,.003f)||
           !near(a.z,b.sound,1e-4f,.003f)||!near(a.w,b.temperature,1.f,.001f)){
            std::cerr<<"Mismatch "<<i<<" query "<<queries[i].x<<' '<<queries[i].y<<' '<<queries[i].z<<' '<<queries[i].w
                     <<" expected "<<b.u<<' '<<b.pressure<<' '<<b.sound<<' '<<b.temperature
                     <<" actual "<<a.x<<' '<<a.y<<' '<<a.z<<' '<<a.w<<'\n';return 1;
        }
    }
    vkDestroyCommandPool(device,cmdpool,nullptr);vkDestroyPipeline(device,pipeline,nullptr);vkDestroyShaderModule(device,shader,nullptr);
    vkDestroyPipelineLayout(device,layout,nullptr);vkDestroyDescriptorPool(device,pool,nullptr);vkDestroyDescriptorSetLayout(device,setLayout,nullptr);
    for(auto b:buffers){vkUnmapMemory(device,b.memory);vkDestroyBuffer(device,b.buffer,nullptr);vkFreeMemory(device,b.memory,nullptr);}
    vkDestroyDevice(device,nullptr);destroyDebug(instance,messenger,nullptr);vkDestroyInstance(instance,nullptr);
    assert(errors==0);std::cout<<"PASS GPU ANEOS: "<<expected.size()<<" states, CPU agreement and bounds under synchronization validation\n";
}
