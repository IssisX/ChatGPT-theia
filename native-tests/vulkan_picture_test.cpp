// Headless graphics check of the production particle shader and replay endpoints.
// Software Vulkan validation is not a substitute for Adreno device testing.
#include <vulkan/vulkan.h>
#include "physics.h"
#include <cstdint>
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
        VkPhysicalDeviceVulkan13Features f{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};VkPhysicalDeviceFeatures2 f2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};f2.pNext=&f;vkGetPhysicalDeviceFeatures2(d,&f2);if(!f.synchronization2||!f.dynamicRendering)continue;
        uint32_t qn=0;vkGetPhysicalDeviceQueueFamilyProperties(d,&qn,nullptr);std::vector<VkQueueFamilyProperties> qp(qn);vkGetPhysicalDeviceQueueFamilyProperties(d,&qn,qp.data());
        for(uint32_t i=0;i<qn;i++)if(qp[i].queueFlags&VK_QUEUE_GRAPHICS_BIT){physical=d;family=i;break;}
        if(physical)break;
    }
    assert(physical);VkPhysicalDeviceProperties prop{};vkGetPhysicalDeviceProperties(physical,&prop);std::cout<<prop.deviceName<<'\n';
    float priority=1;VkDeviceQueueCreateInfo qi{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};qi.queueFamilyIndex=family;qi.queueCount=1;qi.pQueuePriorities=&priority;
    VkPhysicalDeviceVulkan13Features f{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};f.synchronization2=VK_TRUE;f.dynamicRendering=VK_TRUE;
    VkDeviceCreateInfo dc{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};dc.pNext=&f;dc.queueCreateInfoCount=1;dc.pQueueCreateInfos=&qi;
    VkDevice device{};check(vkCreateDevice(physical,&dc,nullptr,&device));VkQueue queue{};vkGetDeviceQueue(device,family,0,&queue);
    VkPhysicalDeviceMemoryProperties mp{};vkGetPhysicalDeviceMemoryProperties(physical,&mp);
    auto buffer=[&](VkDeviceSize size){
        Buf b;VkBufferCreateInfo bi{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};bi.size=size;bi.usage=VK_BUFFER_USAGE_STORAGE_BUFFER_BIT|VK_BUFFER_USAGE_TRANSFER_DST_BIT;bi.sharingMode=VK_SHARING_MODE_EXCLUSIVE;
        check(vkCreateBuffer(device,&bi,nullptr,&b.buffer));VkMemoryRequirements req{};vkGetBufferMemoryRequirements(device,b.buffer,&req);
        uint32_t mt=0;for(;mt<mp.memoryTypeCount;mt++)if((req.memoryTypeBits&(1u<<mt))&&(mp.memoryTypes[mt].propertyFlags&6)==6)break;
        assert(mt<mp.memoryTypeCount);VkMemoryAllocateInfo ma{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};ma.allocationSize=req.size;ma.memoryTypeIndex=mt;
        check(vkAllocateMemory(device,&ma,nullptr,&b.memory));check(vkBindBufferMemory(device,b.buffer,b.memory,0));check(vkMapMemory(device,b.memory,0,size,0,&b.data));return b;
    };
    using namespace impact;
    constexpr uint32_t W=128,H=128;
    auto first=buffer(sizeof(Particle)),second=buffer(sizeof(Particle)),readback=buffer(W*H*4);
    Particle a{},b{};a.pos={-.8f,0,0,1};a.therm={.2f,.1f,2500,0};b=a;b.pos.x=.8f;
    std::memcpy(first.data,&a,sizeof(a));std::memcpy(second.data,&b,sizeof(b));
    VkImageCreateInfo imageInfo{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};imageInfo.imageType=VK_IMAGE_TYPE_2D;imageInfo.format=VK_FORMAT_R8G8B8A8_UNORM;
    imageInfo.extent={W,H,1};imageInfo.mipLevels=1;imageInfo.arrayLayers=1;imageInfo.samples=VK_SAMPLE_COUNT_1_BIT;imageInfo.tiling=VK_IMAGE_TILING_OPTIMAL;
    imageInfo.usage=VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT|VK_IMAGE_USAGE_TRANSFER_SRC_BIT;imageInfo.initialLayout=VK_IMAGE_LAYOUT_UNDEFINED;
    VkImage picture{};check(vkCreateImage(device,&imageInfo,nullptr,&picture));
    VkMemoryRequirements req{};vkGetImageMemoryRequirements(device,picture,&req);
    uint32_t mt=0;while(mt<mp.memoryTypeCount&&!(req.memoryTypeBits&(1u<<mt)))++mt;assert(mt<mp.memoryTypeCount);
    VkMemoryAllocateInfo ma{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};ma.allocationSize=req.size;ma.memoryTypeIndex=mt;VkDeviceMemory imageMemory{};
    check(vkAllocateMemory(device,&ma,nullptr,&imageMemory));check(vkBindImageMemory(device,picture,imageMemory,0));
    VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};vi.image=picture;vi.viewType=VK_IMAGE_VIEW_TYPE_2D;vi.format=imageInfo.format;vi.subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1};
    VkImageView imageView{};check(vkCreateImageView(device,&vi,nullptr,&imageView));
    VkDescriptorSetLayoutBinding bd[2]={{0,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,1,VK_SHADER_STAGE_VERTEX_BIT,nullptr},{1,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,1,VK_SHADER_STAGE_VERTEX_BIT,nullptr}};
    VkDescriptorSetLayoutCreateInfo sl{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};sl.bindingCount=2;sl.pBindings=bd;VkDescriptorSetLayout ds{};check(vkCreateDescriptorSetLayout(device,&sl,nullptr,&ds));
    VkDescriptorPoolSize ps{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,2};VkDescriptorPoolCreateInfo pd{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};pd.maxSets=1;pd.poolSizeCount=1;pd.pPoolSizes=&ps;VkDescriptorPool pool{};check(vkCreateDescriptorPool(device,&pd,nullptr,&pool));
    VkDescriptorSetAllocateInfo sa{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};sa.descriptorPool=pool;sa.descriptorSetCount=1;sa.pSetLayouts=&ds;VkDescriptorSet set{};check(vkAllocateDescriptorSets(device,&sa,&set));
    auto bind=[&](VkBuffer left,VkBuffer right){
        VkDescriptorBufferInfo infos[]={{left,0,sizeof(Particle)},{right,0,sizeof(Particle)}};VkWriteDescriptorSet writes[2]{};
        for(uint32_t i=0;i<2;i++){writes[i].sType=VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;writes[i].dstSet=set;writes[i].dstBinding=i;writes[i].descriptorCount=1;writes[i].descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;writes[i].pBufferInfo=&infos[i];}
        vkUpdateDescriptorSets(device,2,writes,0,nullptr);
    };
    VkPushConstantRange pc{VK_SHADER_STAGE_VERTEX_BIT,0,32};VkPipelineLayoutCreateInfo li{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};li.setLayoutCount=1;li.pSetLayouts=&ds;li.pushConstantRangeCount=1;li.pPushConstantRanges=&pc;VkPipelineLayout layout{};check(vkCreatePipelineLayout(device,&li,nullptr,&layout));
    auto shader=[&](const char* path){std::ifstream in(path,std::ios::binary|std::ios::ate);assert(in);auto bytes=in.tellg();assert(bytes>0&&bytes%4==0);
        std::vector<uint32_t> data(size_t(bytes)/4);in.seekg(0);in.read(reinterpret_cast<char*>(data.data()),bytes);assert(in);
        VkShaderModuleCreateInfo sm{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};sm.codeSize=size_t(bytes);sm.pCode=data.data();VkShaderModule x{};check(vkCreateShaderModule(device,&sm,nullptr,&x));return x;};
    VkShaderModule vs=shader(argv[1]),fs=shader(argv[2]);
    VkPipelineShaderStageCreateInfo stages[2]={{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,nullptr,0,VK_SHADER_STAGE_VERTEX_BIT,vs,"main",nullptr},
        {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,nullptr,0,VK_SHADER_STAGE_FRAGMENT_BIT,fs,"main",nullptr}};
    VkPipelineVertexInputStateCreateInfo vert{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};ia.topology=VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    VkViewport vp{0,0,float(W),float(H),0,1};VkRect2D rect{{0,0},{W,H}};
    VkPipelineViewportStateCreateInfo viewport{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};viewport.viewportCount=1;viewport.pViewports=&vp;viewport.scissorCount=1;viewport.pScissors=&rect;
    VkPipelineRasterizationStateCreateInfo raster{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};raster.polygonMode=VK_POLYGON_MODE_FILL;raster.cullMode=VK_CULL_MODE_NONE;raster.frontFace=VK_FRONT_FACE_CLOCKWISE;raster.lineWidth=1;
    VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};ms.rasterizationSamples=VK_SAMPLE_COUNT_1_BIT;
    VkPipelineColorBlendAttachmentState attachment{};attachment.colorWriteMask=VK_COLOR_COMPONENT_R_BIT|VK_COLOR_COMPONENT_G_BIT|VK_COLOR_COMPONENT_B_BIT|VK_COLOR_COMPONENT_A_BIT;
    VkPipelineColorBlendStateCreateInfo blend{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};blend.attachmentCount=1;blend.pAttachments=&attachment;
    VkPipelineRenderingCreateInfo rendering{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};rendering.colorAttachmentCount=1;rendering.pColorAttachmentFormats=&imageInfo.format;
    VkGraphicsPipelineCreateInfo gp{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};gp.pNext=&rendering;gp.stageCount=2;gp.pStages=stages;gp.pVertexInputState=&vert;gp.pInputAssemblyState=&ia;gp.pViewportState=&viewport;gp.pRasterizationState=&raster;gp.pMultisampleState=&ms;gp.pColorBlendState=&blend;gp.layout=layout;VkPipeline pipe{};check(vkCreateGraphicsPipelines(device,VK_NULL_HANDLE,1,&gp,nullptr,&pipe));
    VkCommandPoolCreateInfo ci{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};ci.queueFamilyIndex=family;ci.flags=VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;VkCommandPool cmdpool{};check(vkCreateCommandPool(device,&ci,nullptr,&cmdpool));
    VkCommandBufferAllocateInfo ca{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};ca.commandPool=cmdpool;ca.level=VK_COMMAND_BUFFER_LEVEL_PRIMARY;ca.commandBufferCount=1;VkCommandBuffer cmd{};check(vkAllocateCommandBuffers(device,&ca,&cmd));
    auto transition=[&](VkImageLayout from,VkImageLayout to,VkPipelineStageFlags2 src,VkAccessFlags2 sr,VkPipelineStageFlags2 dst,VkAccessFlags2 dr){
        VkImageMemoryBarrier2 b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};b.srcStageMask=src;b.srcAccessMask=sr;b.dstStageMask=dst;b.dstAccessMask=dr;b.oldLayout=from;b.newLayout=to;b.image=picture;b.subresourceRange=vi.subresourceRange;b.srcQueueFamilyIndex=b.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;
        VkDependencyInfo dep{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};dep.imageMemoryBarrierCount=1;dep.pImageMemoryBarriers=&b;vkCmdPipelineBarrier2(cmd,&dep);
    };
    auto render=[&](float factor,bool live){
        bind(first.buffer,live?first.buffer:second.buffer);
        check(vkResetCommandBuffer(cmd,0));VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};check(vkBeginCommandBuffer(cmd,&begin));
        VkMemoryBarrier2 host{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};host.srcStageMask=VK_PIPELINE_STAGE_2_HOST_BIT;host.srcAccessMask=VK_ACCESS_2_HOST_WRITE_BIT;host.dstStageMask=VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT;host.dstAccessMask=VK_ACCESS_2_SHADER_READ_BIT;
        VkDependencyInfo dep{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};dep.memoryBarrierCount=1;dep.pMemoryBarriers=&host;vkCmdPipelineBarrier2(cmd,&dep);
        transition(VK_IMAGE_LAYOUT_UNDEFINED,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,VK_PIPELINE_STAGE_2_NONE,0,VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
        VkRenderingAttachmentInfo color{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};color.imageView=imageView;color.imageLayout=VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;color.loadOp=VK_ATTACHMENT_LOAD_OP_CLEAR;color.storeOp=VK_ATTACHMENT_STORE_OP_STORE;color.clearValue.color={{0,0,0,1}};
        VkRenderingInfo ri{VK_STRUCTURE_TYPE_RENDERING_INFO};ri.renderArea=rect;ri.layerCount=1;ri.colorAttachmentCount=1;ri.pColorAttachments=&color;vkCmdBeginRendering(cmd,&ri);
        vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,pipe);vkCmdBindDescriptorSets(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,layout,0,1,&set,0,nullptr);
        const float push[8]={0,0,3,1,.2f,0,factor,0};vkCmdPushConstants(cmd,layout,VK_SHADER_STAGE_VERTEX_BIT,0,32,push);vkCmdDraw(cmd,6,1,0,0);vkCmdEndRendering(cmd);
        transition(VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,VK_PIPELINE_STAGE_2_TRANSFER_BIT,VK_ACCESS_2_TRANSFER_READ_BIT);
        VkBufferImageCopy copy{};copy.imageSubresource={VK_IMAGE_ASPECT_COLOR_BIT,0,0,1};copy.imageExtent={W,H,1};vkCmdCopyImageToBuffer(cmd,picture,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,readback.buffer,1,&copy);
        VkMemoryBarrier2 finish{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};finish.srcStageMask=VK_PIPELINE_STAGE_2_TRANSFER_BIT;finish.srcAccessMask=VK_ACCESS_2_TRANSFER_WRITE_BIT;finish.dstStageMask=VK_PIPELINE_STAGE_2_HOST_BIT;finish.dstAccessMask=VK_ACCESS_2_HOST_READ_BIT;dep.pMemoryBarriers=&finish;vkCmdPipelineBarrier2(cmd,&dep);
        check(vkEndCommandBuffer(cmd));VkSubmitInfo s{VK_STRUCTURE_TYPE_SUBMIT_INFO};s.commandBufferCount=1;s.pCommandBuffers=&cmd;check(vkQueueSubmit(queue,1,&s,VK_NULL_HANDLE));check(vkQueueWaitIdle(queue));
        const auto* p=static_cast<const uint8_t*>(readback.data);double sum=0;uint32_t found=0;
        for(uint32_t y=0;y<H;y++)for(uint32_t x=0;x<W;x++){const auto* q=p+4*(y*W+x);if(q[0]+q[1]+q[2]>10){sum+=x;++found;}}
        assert(found>100);return sum/found;
    };
    double left=render(0,false),middle=render(.5f,false),right=render(1,false),returned=render(0,true);
    std::cout<<"Replay picture centroids "<<left<<" -> "<<middle<<" -> "<<right<<" ; live "<<returned<<'\n';
    assert(left<middle-20&&right>middle+20&&std::abs(middle-(left+right)/2)<1&&left==returned);
    assert(std::memcmp(first.data,&a,sizeof(a))==0&&std::memcmp(second.data,&b,sizeof(b))==0);
    vkDestroyCommandPool(device,cmdpool,nullptr);vkDestroyPipeline(device,pipe,nullptr);vkDestroyShaderModule(device,vs,nullptr);vkDestroyShaderModule(device,fs,nullptr);vkDestroyPipelineLayout(device,layout,nullptr);vkDestroyDescriptorPool(device,pool,nullptr);vkDestroyDescriptorSetLayout(device,ds,nullptr);
    vkDestroyImageView(device,imageView,nullptr);vkDestroyImage(device,picture,nullptr);vkFreeMemory(device,imageMemory,nullptr);
    for(auto b:{first,second,readback}){vkUnmapMemory(device,b.memory);vkDestroyBuffer(device,b.buffer,nullptr);vkFreeMemory(device,b.memory,nullptr);}
    vkDestroyDevice(device,nullptr);destroyDebug(instance,messenger,nullptr);vkDestroyInstance(instance,nullptr);assert(errors==0);
    std::cout<<"PASS actual replay shader endpoint interpolation, reverse/live return and unchanged particle buffers\n";
}
