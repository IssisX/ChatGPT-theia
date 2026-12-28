// Headless execution of the same solver module used on Android.
// Software Vulkan validation is not a substitute for Adreno device testing.
#include <vulkan/vulkan.h>
#include "physics.h"
#include <array>
#include <cassert>
#include <cstring>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <vector>
#include <atomic>
#include <limits>

static std::atomic<int> errors{0};
static VKAPI_ATTR VkBool32 VKAPI_CALL report(VkDebugUtilsMessageSeverityFlagBitsEXT s,
    VkDebugUtilsMessageTypeFlagsEXT, const VkDebugUtilsMessengerCallbackDataEXT* d, void*) {
    if (s & VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT) ++errors;
    std::cerr << d->pMessage << '\n'; return VK_FALSE;
}
static void check(VkResult r){if(r!=VK_SUCCESS)throw std::runtime_error("Vulkan result "+std::to_string(r));}
struct Push {uint32_t count,stage;float dt,h,soft,cooling,spare,spare2;};
struct Buf {VkBuffer buffer{};VkDeviceMemory memory{};void* data{};};
int main(int argc,char** argv){
    if(argc!=2) return 2;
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
    constexpr uint32_t count=65;
    auto particles=buffer(count*sizeof(impact::Particle)),force=buffer(count*sizeof(impact::V4));
    VkDescriptorSetLayoutBinding bindings[]={{0,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,1,VK_SHADER_STAGE_COMPUTE_BIT,nullptr},{1,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,1,VK_SHADER_STAGE_COMPUTE_BIT,nullptr}};
    VkDescriptorSetLayoutCreateInfo sl{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};sl.bindingCount=2;sl.pBindings=bindings;VkDescriptorSetLayout setLayout{};check(vkCreateDescriptorSetLayout(device,&sl,nullptr,&setLayout));
    VkDescriptorPoolSize ps{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,2};VkDescriptorPoolCreateInfo pd{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};pd.maxSets=1;pd.poolSizeCount=1;pd.pPoolSizes=&ps;VkDescriptorPool pool{};check(vkCreateDescriptorPool(device,&pd,nullptr,&pool));
    VkDescriptorSetAllocateInfo sa{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};sa.descriptorPool=pool;sa.descriptorSetCount=1;sa.pSetLayouts=&setLayout;VkDescriptorSet set{};check(vkAllocateDescriptorSets(device,&sa,&set));
    VkDescriptorBufferInfo infos[]={{particles.buffer,0,VK_WHOLE_SIZE},{force.buffer,0,VK_WHOLE_SIZE}};
    VkWriteDescriptorSet w[2]{};for(int i=0;i<2;i++){w[i].sType=VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;w[i].dstSet=set;w[i].dstBinding=i;w[i].descriptorCount=1;w[i].descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;w[i].pBufferInfo=&infos[i];}
    vkUpdateDescriptorSets(device,2,w,0,nullptr);
    VkPushConstantRange pc{VK_SHADER_STAGE_COMPUTE_BIT,0,sizeof(Push)};VkPipelineLayoutCreateInfo li{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};li.setLayoutCount=1;li.pSetLayouts=&setLayout;li.pushConstantRangeCount=1;li.pPushConstantRanges=&pc;VkPipelineLayout layout{};check(vkCreatePipelineLayout(device,&li,nullptr,&layout));
    std::ifstream in(argv[1],std::ios::binary|std::ios::ate);assert(in);auto bytes=in.tellg();assert(bytes>0&&bytes%4==0);std::vector<uint32_t> spv(size_t(bytes)/4);in.seekg(0);in.read(reinterpret_cast<char*>(spv.data()),bytes);assert(in);
    VkShaderModuleCreateInfo sm{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};sm.codeSize=size_t(bytes);sm.pCode=spv.data();VkShaderModule shader{};check(vkCreateShaderModule(device,&sm,nullptr,&shader));
    VkComputePipelineCreateInfo cp{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};cp.layout=layout;cp.stage={VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,nullptr,0,VK_SHADER_STAGE_COMPUTE_BIT,shader,"main",nullptr};VkPipeline pipeline{};check(vkCreateComputePipelines(device,VK_NULL_HANDLE,1,&cp,nullptr,&pipeline));
    VkCommandPoolCreateInfo ci{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};ci.queueFamilyIndex=family;ci.flags=VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;VkCommandPool cmdpool{};check(vkCreateCommandPool(device,&ci,nullptr,&cmdpool));
    VkCommandBufferAllocateInfo ca{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};ca.commandPool=cmdpool;ca.level=VK_COMMAND_BUFFER_LEVEL_PRIMARY;ca.commandBufferCount=1;VkCommandBuffer cmd{};check(vkAllocateCommandBuffers(device,&ca,&cmd));
    auto barrier=[&](VkPipelineStageFlags2 src,VkAccessFlags2 a,VkPipelineStageFlags2 dst,VkAccessFlags2 b){VkMemoryBarrier2 m{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};m.srcStageMask=src;m.srcAccessMask=a;m.dstStageMask=dst;m.dstAccessMask=b;VkDependencyInfo dep{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};dep.memoryBarrierCount=1;dep.pMemoryBarriers=&m;vkCmdPipelineBarrier2(cmd,&dep);};
    auto run=[&](std::vector<impact::Particle> scene){
        std::memcpy(particles.data,scene.data(),scene.size()*sizeof(scene[0]));
        auto* accelerations=static_cast<impact::V4*>(force.data);for(uint32_t i=0;i<count;i++) accelerations[i]={NAN,NAN,NAN,NAN};
        check(vkResetCommandBuffer(cmd,0));VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};check(vkBeginCommandBuffer(cmd,&begin));
        barrier(VK_PIPELINE_STAGE_2_HOST_BIT,VK_ACCESS_2_HOST_WRITE_BIT,VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,VK_ACCESS_2_SHADER_READ_BIT|VK_ACCESS_2_SHADER_WRITE_BIT);
        vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,pipeline);vkCmdBindDescriptorSets(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,layout,0,1,&set,0,nullptr);
        for(int j=0;j<60;j++)for(uint32_t stage:{0u,1u,2u,0u,1u,3u}){
            Push p{count,stage,.002f,.18f,.036f,.0001f,0,0};vkCmdPushConstants(cmd,layout,VK_SHADER_STAGE_COMPUTE_BIT,0,sizeof(p),&p);vkCmdDispatch(cmd,(count+63)/64,1,1);
            barrier(VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,VK_ACCESS_2_SHADER_WRITE_BIT,VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,VK_ACCESS_2_SHADER_READ_BIT|VK_ACCESS_2_SHADER_WRITE_BIT);
        }
        barrier(VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,VK_ACCESS_2_SHADER_WRITE_BIT,VK_PIPELINE_STAGE_2_HOST_BIT,VK_ACCESS_2_HOST_READ_BIT);
        check(vkEndCommandBuffer(cmd));VkSubmitInfo s{VK_STRUCTURE_TYPE_SUBMIT_INFO};s.commandBufferCount=1;s.pCommandBuffers=&cmd;check(vkQueueSubmit(queue,1,&s,VK_NULL_HANDLE));check(vkQueueWaitIdle(queue));
        std::vector<impact::Particle> result(count);std::memcpy(result.data(),particles.data,result.size()*sizeof(result[0]));
        for(uint32_t i=0;i<count;i++){
            std::array<float,16> raw{};std::memcpy(raw.data(),&result[i],sizeof(result[i]));for(float x:raw)assert(std::isfinite(x));
            std::array<float,4> fraw{};std::memcpy(fraw.data(),&accelerations[i],sizeof(accelerations[i]));for(float x:fraw)assert(std::isfinite(x));
            assert(result[i].pos.w==scene[i].pos.w&&std::memcmp(&result[i].home,&scene[i].home,16)==0);
        }
        return result;
    };
    impact::Params params;params.count=count;auto scene=impact::makeScene(params);auto a=run(scene),b=run(scene);assert(std::memcmp(a.data(),b.data(),a.size()*sizeof(a[0]))==0);
    for(auto& p:scene)p.pos.x=std::nextafter(p.pos.x,std::numeric_limits<float>::infinity());
    auto c=run(scene);for(uint32_t i=0;i<count;i++)assert(std::abs(a[i].pos.x-c[i].pos.x)<.001f);
    vkDestroyCommandPool(device,cmdpool,nullptr);vkDestroyPipeline(device,pipeline,nullptr);vkDestroyShaderModule(device,shader,nullptr);vkDestroyPipelineLayout(device,layout,nullptr);vkDestroyDescriptorPool(device,pool,nullptr);vkDestroyDescriptorSetLayout(device,setLayout,nullptr);
    for(auto b:{particles,force}){vkUnmapMemory(device,b.memory);vkDestroyBuffer(device,b.buffer,nullptr);vkFreeMemory(device,b.memory,nullptr);}
    vkDestroyDevice(device,nullptr);destroyDebug(instance,messenger,nullptr);vkDestroyInstance(instance,nullptr);
    assert(errors==0);std::cout<<"PASS: Vulkan validation + synchronization, NaN-poisoned force buffer, repeatability, 1-ULP position perturbation (65 particles, 60 steps)\n";
}
