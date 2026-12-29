// Headless graphics check of the production particle shader and replay endpoints.
// Software Vulkan validation is not a substitute for Adreno device testing.
#include <vulkan/vulkan.h>
#include "physics.h"
#include "planet_profile.h"
#include "orbit_preview.h"
#include "camera_fit.h"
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
    if(argc!=8&&argc!=9) return 2;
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
    constexpr uint32_t W=512,H=512,N=10000;
    auto first=buffer(N*sizeof(Particle)),second=buffer(N*sizeof(Particle)),readback=buffer(W*H*4),guideBuffer=buffer(256*sizeof(PreviewSegment));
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
    struct Image {VkImage im{};VkImageView view{};VkDeviceMemory mem{};VkImageAspectFlags aspect{};};
    auto attachmentImage=[&](VkFormat format,VkImageUsageFlags usage,VkImageAspectFlags aspect){
        Image out{};out.aspect=aspect;
        VkImageCreateInfo ci=imageInfo;ci.format=format;ci.usage=usage;
        check(vkCreateImage(device,&ci,nullptr,&out.im));VkMemoryRequirements r{};vkGetImageMemoryRequirements(device,out.im,&r);
        uint32_t m=0;while(m<mp.memoryTypeCount&&!(r.memoryTypeBits&(1u<<m)))++m;assert(m<mp.memoryTypeCount);
        VkMemoryAllocateInfo alloc{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};alloc.allocationSize=r.size;alloc.memoryTypeIndex=m;
        check(vkAllocateMemory(device,&alloc,nullptr,&out.mem));check(vkBindImageMemory(device,out.im,out.mem,0));
        VkImageViewCreateInfo v=vi;v.image=out.im;v.format=format;v.subresourceRange.aspectMask=aspect;
        check(vkCreateImageView(device,&v,nullptr,&out.view));return out;
    };
    Image matter=attachmentImage(VK_FORMAT_R16G16B16A16_SFLOAT,VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT|VK_IMAGE_USAGE_SAMPLED_BIT,VK_IMAGE_ASPECT_COLOR_BIT);
    Image depth=attachmentImage(VK_FORMAT_D32_SFLOAT,VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT|VK_IMAGE_USAGE_SAMPLED_BIT,VK_IMAGE_ASPECT_DEPTH_BIT);
    VkDescriptorSetLayoutBinding bd[2]={{0,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,1,VK_SHADER_STAGE_VERTEX_BIT,nullptr},{1,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,1,VK_SHADER_STAGE_VERTEX_BIT,nullptr}};
    VkDescriptorSetLayoutCreateInfo sl{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};sl.bindingCount=2;sl.pBindings=bd;VkDescriptorSetLayout ds{};check(vkCreateDescriptorSetLayout(device,&sl,nullptr,&ds));
    VkDescriptorPoolSize ps{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,2};VkDescriptorPoolCreateInfo pd{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};pd.maxSets=1;pd.poolSizeCount=1;pd.pPoolSizes=&ps;VkDescriptorPool pool{};check(vkCreateDescriptorPool(device,&pd,nullptr,&pool));
    VkDescriptorSetAllocateInfo sa{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};sa.descriptorPool=pool;sa.descriptorSetCount=1;sa.pSetLayouts=&ds;VkDescriptorSet set{};check(vkAllocateDescriptorSets(device,&sa,&set));
    auto bind=[&](VkBuffer left,VkBuffer right){
        VkDescriptorBufferInfo infos[]={{left,0,N*sizeof(Particle)},{right,0,N*sizeof(Particle)}};VkWriteDescriptorSet writes[2]{};
        for(uint32_t i=0;i<2;i++){writes[i].sType=VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;writes[i].dstSet=set;writes[i].dstBinding=i;writes[i].descriptorCount=1;writes[i].descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;writes[i].pBufferInfo=&infos[i];}
        vkUpdateDescriptorSets(device,2,writes,0,nullptr);
    };
    VkPushConstantRange pc{VK_SHADER_STAGE_VERTEX_BIT,0,48};VkPipelineLayoutCreateInfo li{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};li.setLayoutCount=1;li.pSetLayouts=&ds;li.pushConstantRangeCount=1;li.pPushConstantRanges=&pc;VkPipelineLayout layout{};check(vkCreatePipelineLayout(device,&li,nullptr,&layout));
    VkDescriptorSetLayoutBinding sampled[2]={{0,VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,1,VK_SHADER_STAGE_FRAGMENT_BIT,nullptr},{1,VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,1,VK_SHADER_STAGE_FRAGMENT_BIT,nullptr}};
    sl.pBindings=sampled;VkDescriptorSetLayout surfaceLayout{};check(vkCreateDescriptorSetLayout(device,&sl,nullptr,&surfaceLayout));
    VkDescriptorPoolSize samples{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,2};pd.pPoolSizes=&samples;VkDescriptorPool surfacePool{};check(vkCreateDescriptorPool(device,&pd,nullptr,&surfacePool));
    sa.descriptorPool=surfacePool;sa.pSetLayouts=&surfaceLayout;VkDescriptorSet surfaceSet{};check(vkAllocateDescriptorSets(device,&sa,&surfaceSet));
    VkSamplerCreateInfo sci{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};sci.magFilter=sci.minFilter=VK_FILTER_NEAREST;sci.mipmapMode=VK_SAMPLER_MIPMAP_MODE_NEAREST;sci.addressModeU=sci.addressModeV=sci.addressModeW=VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;VkSampler sampler{};check(vkCreateSampler(device,&sci,nullptr,&sampler));
    VkDescriptorImageInfo infos[2]={{sampler,matter.view,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},{sampler,depth.view,VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL}};VkWriteDescriptorSet writes[2]{};
    for(uint32_t i=0;i<2;i++){writes[i].sType=VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;writes[i].dstSet=surfaceSet;writes[i].dstBinding=i;writes[i].descriptorCount=1;writes[i].descriptorType=VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;writes[i].pImageInfo=&infos[i];}
    vkUpdateDescriptorSets(device,2,writes,0,nullptr);
    pc.stageFlags=VK_SHADER_STAGE_FRAGMENT_BIT;pc.size=32;li.pSetLayouts=&surfaceLayout;VkPipelineLayout surfacePL{};check(vkCreatePipelineLayout(device,&li,nullptr,&surfacePL));
    VkDescriptorSetLayoutBinding guideBinding{0,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,1,VK_SHADER_STAGE_VERTEX_BIT,nullptr};
    sl.bindingCount=1;sl.pBindings=&guideBinding;VkDescriptorSetLayout guideLayout{};check(vkCreateDescriptorSetLayout(device,&sl,nullptr,&guideLayout));
    VkDescriptorPoolSize guideSize{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,1};pd.pPoolSizes=&guideSize;VkDescriptorPool guidePool{};check(vkCreateDescriptorPool(device,&pd,nullptr,&guidePool));
    sa.descriptorPool=guidePool;sa.pSetLayouts=&guideLayout;VkDescriptorSet guideSet{};check(vkAllocateDescriptorSets(device,&sa,&guideSet));
    VkDescriptorBufferInfo guideInfo{guideBuffer.buffer,0,256*sizeof(PreviewSegment)};VkWriteDescriptorSet gw{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};gw.dstSet=guideSet;gw.dstBinding=0;gw.descriptorCount=1;gw.descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;gw.pBufferInfo=&guideInfo;vkUpdateDescriptorSets(device,1,&gw,0,nullptr);
    pc.stageFlags=VK_SHADER_STAGE_VERTEX_BIT;li.pSetLayouts=&guideLayout;VkPipelineLayout guidePL{};check(vkCreatePipelineLayout(device,&li,nullptr,&guidePL));
    auto shader=[&](const char* path){std::ifstream in(path,std::ios::binary|std::ios::ate);assert(in);auto bytes=in.tellg();assert(bytes>0&&bytes%4==0);
        std::vector<uint32_t> data(size_t(bytes)/4);in.seekg(0);in.read(reinterpret_cast<char*>(data.data()),bytes);assert(in);
        VkShaderModuleCreateInfo sm{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};sm.codeSize=size_t(bytes);sm.pCode=data.data();VkShaderModule x{};check(vkCreateShaderModule(device,&sm,nullptr,&x));return x;};
    VkShaderModule vs=shader(argv[1]),fs=shader(argv[2]),sv=shader(argv[3]),sf=shader(argv[4]),gv=shader(argv[6]),gf=shader(argv[7]);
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
    VkPipelineRenderingCreateInfo rendering{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};rendering.colorAttachmentCount=1;rendering.pColorAttachmentFormats=&imageInfo.format;rendering.depthAttachmentFormat=VK_FORMAT_D32_SFLOAT;
    VkPipelineDepthStencilStateCreateInfo depthState{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};depthState.depthTestEnable=depthState.depthWriteEnable=VK_TRUE;depthState.depthCompareOp=VK_COMPARE_OP_LESS;
    VkGraphicsPipelineCreateInfo gp{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};gp.pNext=&rendering;gp.stageCount=2;gp.pStages=stages;gp.pVertexInputState=&vert;gp.pInputAssemblyState=&ia;gp.pViewportState=&viewport;gp.pRasterizationState=&raster;gp.pMultisampleState=&ms;gp.pColorBlendState=&blend;gp.pDepthStencilState=&depthState;gp.layout=layout;VkPipeline pipe{};check(vkCreateGraphicsPipelines(device,VK_NULL_HANDLE,1,&gp,nullptr,&pipe));
    VkFormat mf=VK_FORMAT_R16G16B16A16_SFLOAT;rendering.pColorAttachmentFormats=&mf;VkPipeline particles{};check(vkCreateGraphicsPipelines(device,VK_NULL_HANDLE,1,&gp,nullptr,&particles));
    depthState.depthWriteEnable=VK_FALSE;attachment.colorWriteMask=0x7;attachment.blendEnable=VK_TRUE;attachment.srcColorBlendFactor=attachment.dstColorBlendFactor=VK_BLEND_FACTOR_ONE;attachment.colorBlendOp=VK_BLEND_OP_ADD;
    VkPipeline vapor{};check(vkCreateGraphicsPipelines(device,VK_NULL_HANDLE,1,&gp,nullptr,&vapor));
    attachment.blendEnable=VK_FALSE;attachment.colorWriteMask=0xf;
    rendering.pColorAttachmentFormats=&imageInfo.format;rendering.depthAttachmentFormat=VK_FORMAT_UNDEFINED;depthState.depthTestEnable=depthState.depthWriteEnable=VK_FALSE;stages[0].module=sv;stages[1].module=sf;gp.layout=surfacePL;VkPipeline composite{};check(vkCreateGraphicsPipelines(device,VK_NULL_HANDLE,1,&gp,nullptr,&composite));
    stages[0].module=gv;stages[1].module=gf;gp.layout=guidePL;VkPipeline guides{};check(vkCreateGraphicsPipelines(device,VK_NULL_HANDLE,1,&gp,nullptr,&guides));
    VkCommandPoolCreateInfo ci{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};ci.queueFamilyIndex=family;ci.flags=VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;VkCommandPool cmdpool{};check(vkCreateCommandPool(device,&ci,nullptr,&cmdpool));
    VkCommandBufferAllocateInfo ca{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};ca.commandPool=cmdpool;ca.level=VK_COMMAND_BUFFER_LEVEL_PRIMARY;ca.commandBufferCount=1;VkCommandBuffer cmd{};check(vkAllocateCommandBuffers(device,&ca,&cmd));
    auto transition=[&](VkImage im,VkImageAspectFlags aspect,VkImageLayout from,VkImageLayout to,VkPipelineStageFlags2 src,VkAccessFlags2 sr,VkPipelineStageFlags2 dst,VkAccessFlags2 dr){
        VkImageMemoryBarrier2 b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};b.srcStageMask=src;b.srcAccessMask=sr;b.dstStageMask=dst;b.dstAccessMask=dr;b.oldLayout=from;b.newLayout=to;b.image=im;b.subresourceRange={aspect,0,1,0,1};b.srcQueueFamilyIndex=b.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;
        VkDependencyInfo dep{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};dep.imageMemoryBarrierCount=1;dep.pImageMemoryBarriers=&b;vkCmdPipelineBarrier2(cmd,&dep);
    };
    bool depthReady=false, depthRead=false, matterReady=false;
    constexpr auto DS=VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT|VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT;
    constexpr auto FS=VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, CA=VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
    uint32_t lastFound=0;
    auto render=[&](float factor,bool live,bool smooth=false,uint32_t count=1,float zoom=3.f,float radius=.2f,int view=0,const char* name=nullptr,uint32_t guideCount=0,float shownTime=0.f,float yaw=0.f,float pitch=0.f,float targetX=0.f,float aspect=1.f){
        bind(first.buffer,live?first.buffer:second.buffer);
        check(vkResetCommandBuffer(cmd,0));VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};check(vkBeginCommandBuffer(cmd,&begin));
        VkMemoryBarrier2 host{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};host.srcStageMask=VK_PIPELINE_STAGE_2_HOST_BIT;host.srcAccessMask=VK_ACCESS_2_HOST_WRITE_BIT;host.dstStageMask=VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT;host.dstAccessMask=VK_ACCESS_2_SHADER_READ_BIT;
        VkDependencyInfo dep{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};dep.memoryBarrierCount=1;dep.pMemoryBarriers=&host;vkCmdPipelineBarrier2(cmd,&dep);
        transition(picture,VK_IMAGE_ASPECT_COLOR_BIT,VK_IMAGE_LAYOUT_UNDEFINED,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,VK_PIPELINE_STAGE_2_NONE,0,VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
        transition(depth.im,depth.aspect,depthReady?(depthRead?VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL:VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL):VK_IMAGE_LAYOUT_UNDEFINED,VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,depthReady?(depthRead?FS:DS):VK_PIPELINE_STAGE_2_NONE,depthReady?(depthRead?VK_ACCESS_2_SHADER_SAMPLED_READ_BIT:VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT):0,DS,VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT|VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT);depthReady=true;depthRead=false;
        if(smooth)transition(matter.im,matter.aspect,matterReady?VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL:VK_IMAGE_LAYOUT_UNDEFINED,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,matterReady?FS:VK_PIPELINE_STAGE_2_NONE,matterReady?VK_ACCESS_2_SHADER_SAMPLED_READ_BIT:0,CA,VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
        VkRenderingAttachmentInfo color{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};color.imageView=smooth?matter.view:imageView;color.imageLayout=VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;color.loadOp=VK_ATTACHMENT_LOAD_OP_CLEAR;color.storeOp=VK_ATTACHMENT_STORE_OP_STORE;color.clearValue.color={{0,0,0,0}};
        VkRenderingAttachmentInfo depa{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};depa.imageView=depth.view;depa.imageLayout=VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;depa.loadOp=VK_ATTACHMENT_LOAD_OP_CLEAR;depa.storeOp=smooth?VK_ATTACHMENT_STORE_OP_STORE:VK_ATTACHMENT_STORE_OP_DONT_CARE;depa.clearValue.depthStencil={1.f,0};
        VkRenderingInfo ri{VK_STRUCTURE_TYPE_RENDERING_INFO};ri.renderArea=rect;ri.layerCount=1;ri.colorAttachmentCount=1;ri.pColorAttachments=&color;ri.pDepthAttachment=&depa;vkCmdBeginRendering(cmd,&ri);
        vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,smooth?particles:pipe);vkCmdBindDescriptorSets(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,layout,0,1,&set,0,nullptr);
        float push[12]={yaw,pitch,zoom,aspect,radius,float(view),factor,smooth?1.f:0.f,shownTime,live?0.f:1.f,smooth?1.f:0.f,targetX};vkCmdPushConstants(cmd,layout,VK_SHADER_STAGE_VERTEX_BIT,0,48,push);vkCmdDraw(cmd,6,count,0,0);vkCmdEndRendering(cmd);
        if(smooth){
            transition(matter.im,matter.aspect,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,CA,VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,CA,VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT|VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
            transition(depth.im,depth.aspect,VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,DS,VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,DS,VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT|VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT);
            color.loadOp=depa.loadOp=VK_ATTACHMENT_LOAD_OP_LOAD;vkCmdBeginRendering(cmd,&ri);
            vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,vapor);push[10]=2.f;vkCmdPushConstants(cmd,layout,VK_SHADER_STAGE_VERTEX_BIT,0,48,push);vkCmdDraw(cmd,6,count,0,0);vkCmdEndRendering(cmd);color.loadOp=VK_ATTACHMENT_LOAD_OP_CLEAR;
            transition(matter.im,matter.aspect,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,CA,VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,FS,VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
            transition(depth.im,depth.aspect,VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL,DS,VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,FS,VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);matterReady=depthRead=true;
            color.imageView=imageView;ri.pDepthAttachment=nullptr;vkCmdBeginRendering(cmd,&ri);
            vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,composite);vkCmdBindDescriptorSets(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,surfacePL,0,1,&surfaceSet,0,nullptr);vkCmdPushConstants(cmd,surfacePL,VK_SHADER_STAGE_FRAGMENT_BIT,0,32,push);vkCmdDraw(cmd,3,1,0,0);vkCmdEndRendering(cmd);
        }
        if(guideCount){
            transition(picture,VK_IMAGE_ASPECT_COLOR_BIT,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,CA,VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,CA,VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT|VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
            color.imageView=imageView;color.loadOp=VK_ATTACHMENT_LOAD_OP_LOAD;ri.pDepthAttachment=nullptr;vkCmdBeginRendering(cmd,&ri);
            vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,guides);vkCmdBindDescriptorSets(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,guidePL,0,1,&guideSet,0,nullptr);
            float overlay[8]={yaw,pitch,zoom,aspect,float(W),float(H),targetX,0};vkCmdPushConstants(cmd,guidePL,VK_SHADER_STAGE_VERTEX_BIT,0,32,overlay);vkCmdDraw(cmd,6,guideCount,0,0);vkCmdEndRendering(cmd);
        }
        transition(picture,VK_IMAGE_ASPECT_COLOR_BIT,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,VK_PIPELINE_STAGE_2_TRANSFER_BIT,VK_ACCESS_2_TRANSFER_READ_BIT);
        VkBufferImageCopy copy{};copy.imageSubresource={VK_IMAGE_ASPECT_COLOR_BIT,0,0,1};copy.imageExtent={W,H,1};vkCmdCopyImageToBuffer(cmd,picture,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,readback.buffer,1,&copy);
        VkMemoryBarrier2 finish{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};finish.srcStageMask=VK_PIPELINE_STAGE_2_TRANSFER_BIT;finish.srcAccessMask=VK_ACCESS_2_TRANSFER_WRITE_BIT;finish.dstStageMask=VK_PIPELINE_STAGE_2_HOST_BIT;finish.dstAccessMask=VK_ACCESS_2_HOST_READ_BIT;dep.pMemoryBarriers=&finish;vkCmdPipelineBarrier2(cmd,&dep);
        check(vkEndCommandBuffer(cmd));VkSubmitInfo s{VK_STRUCTURE_TYPE_SUBMIT_INFO};s.commandBufferCount=1;s.pCommandBuffers=&cmd;check(vkQueueSubmit(queue,1,&s,VK_NULL_HANDLE));check(vkQueueWaitIdle(queue));
        const auto* p=static_cast<const uint8_t*>(readback.data);double sum=0;uint32_t found=0;
        for(uint32_t y=0;y<H;y++)for(uint32_t x=0;x<W;x++){const auto* q=p+4*(y*W+x);if(q[0]+q[1]+q[2]>10){sum+=x;++found;}}
        assert(found>100);lastFound=found;
        if(name){std::ofstream out(name,std::ios::binary);out<<"P6\n"<<W<<" "<<H<<"\n255\n";for(uint32_t i=0;i<W*H;i++)out.write(reinterpret_cast<const char*>(p+4*i),3);assert(out);}
        return sum/found;
    };
    double left=render(0,false),middle=render(.5f,false),right=render(1,false),returned=render(0,true);
    std::cout<<"Replay picture centroids "<<left<<" -> "<<middle<<" -> "<<right<<" ; live "<<returned<<'\n';
    assert(left<middle-20&&right>middle+20&&std::abs(middle-(left+right)/2)<1&&left==returned);
    assert(std::memcmp(first.data,&a,sizeof(a))==0&&std::memcmp(second.data,&b,sizeof(b))==0);
    auto shifted=render(0,true,false,1,3,.2f,1,nullptr,0,0,0,0,-.3f);assert(shifted>left+10);
    double surfaceLeft=render(0,false,true),surfaceMid=render(.5f,false,true),surfaceRight=render(1,false,true);
    assert(surfaceLeft<surfaceMid-20&&surfaceRight>surfaceMid+20&&std::abs(surfaceMid-(surfaceLeft+surfaceRight)/2)<1);
    // Actual ANEOS staging, then the same particles in side-by-side picture modes.
    std::ifstream source(argv[5],std::ios::binary|std::ios::ate);assert(source);auto bytes=source.tellg();assert(bytes>0&&bytes%4==0);
    std::vector<uint32_t> table(size_t(bytes)/4);source.seekg(0);source.read(reinterpret_cast<char*>(table.data()),bytes);assert(source);
    EosTable eos{table};Params params;params.count=N;
    auto earth=hydrostaticPlanet(eos,1.,params.core),theia=hydrostaticPlanet(eos,params.massRatio,params.core);
    auto scene=profileScene(params,eos,earth,theia);
    std::memcpy(first.data,scene.particles.data(),N*sizeof(Particle));
    auto raw=render(0,true,false,N,7.8f,.8f*.1f,4,"bare-particles.ppm");
    auto smoothCenter=render(0,true,true,N,7.8f,.8f*.1f,0,"particle-surface.ppm");
    assert(std::abs(raw-smoothCenter)<12);
    const auto* pixels=static_cast<const uint8_t*>(readback.data);
    for(auto [x,y]:{std::pair{0u,0u},std::pair{W-1,0u},std::pair{0u,H-1},std::pair{W-1,H-1}}){const auto* q=pixels+4*(y*W+x);assert(q[0]==0&&q[1]==0&&q[2]==0);}
    assert(std::memcmp(first.data,scene.particles.data(),N*sizeof(Particle))==0);
    auto span=[&]{int low=int(W),high=-1;for(uint32_t y=0;y<H;y++)for(uint32_t x=0;x<W;x++){auto q=pixels+4*(y*W+x);if(q[0]+q[1]+q[2]>30){low=std::min(low,int(x));high=std::max(high,int(x));}}return std::pair{low,high};};
    const auto previousSpan=span();
    const float stagingH=std::cbrt(4.19f/N)*1.3f;
    auto frame=frameApproach(earth.radius,theia.radius,scene.separation,params.massRatio,stagingH);
    render(0,true,true,N,frame.distance,.8f*stagingH,0,"fitted-surface.ppm",0,0,.08f,.17f,frame.targetX);
    auto fittedSpan=span();
    std::cout<<"Fit center "<<frame.targetX<<", distance "<<frame.distance<<", horizontal span "<<previousSpan.second-previousSpan.first<<" -> "<<fittedSpan.second-fittedSpan.first<<std::endl;
    assert(fittedSpan.second-fittedSpan.first>1.2*(previousSpan.second-previousSpan.first));
    assert(fittedSpan.first>int(W*.05)&&fittedSpan.second<int(W*.95));
    auto forecast=predictApproach(scene.particles,earth.radius,theia.radius);
    assert(forecast.hits&&forecast.segments.size()>0&&forecast.segments.size()<256);
    std::memcpy(guideBuffer.data,forecast.segments.data(),forecast.segments.size()*sizeof(PreviewSegment));
    render(0,true,true,N,7.8f,.8f*.1f,0,"approach-forecast.ppm",uint32_t(forecast.segments.size()));
    render(0,true,true,N,frame.distance,.8f*stagingH,0,"fitted-forecast.ppm",uint32_t(forecast.segments.size()),0,.08f,.17f,frame.targetX,.45f);
    uint32_t cyan=0,amber=0;
    for(uint32_t i=0;i<W*H;i++){auto q=pixels+4*i;cyan+=q[0]<90&&q[1]>170&&q[2]>180;amber+=q[0]>235&&q[1]>145&&q[1]<180&&q[2]<75;}
    std::cout<<"Approach overlay pixels: "<<cyan<<" cyan, "<<amber<<" amber\n";
    assert(cyan>20&&amber>20);
    // Exercise the production phase branch against actual EOS states from
    // both materials. Check the center-pixel channel order, not a screenshot
    // label, and prove the same state remains unchanged after rendering.
    struct PhaseCase {Material m;float rho,temp;int kind;};
    const PhaseCase phaseCases[]={
        {Material::Rock,3300,300,1},{Material::Rock,2930,2163,2},
        {Material::Rock,2900,3000,3},{Material::Rock,100,4000,4},
        {Material::Rock,.0001f,4000,5},{Material::Rock,1000,7000,6},
        {Material::Rock,100,300,0},{Material::Iron,8000,300,1},
        {Material::Iron,7090,1809,2},{Material::Iron,7400,2400,3},
        {Material::Iron,3500,9000,6}};
    for(auto c:phaseCases){
        Particle sample{};sample.pos.w=1;float rho=float(c.rho/densityUnit);
        auto state=eos.rhoTemperature(c.m,rho,c.temp);assert(state.inRange);
        sample.therm={rho,state.pressure,state.temperature,float(c.m==Material::Iron)};
        std::memcpy(first.data,&sample,sizeof(sample));render(0,true,false,1,3.f,.2f,5);
        auto q=pixels+4*(H/2*W+W/2);int r=q[0],g=q[1],b=q[2];
        std::cout<<"Phase "<<c.kind<<" material "<<int(c.m)<<" rho "<<c.rho<<" T "<<c.temp<<" pixel "<<r<<","<<g<<","<<b<<'\n';
        switch(c.kind){
            case 0:assert(std::abs(r-g)<=2&&std::abs(g-b)<=2);break;
            case 1:assert(b>g+15&&g>r+15);break;
            case 2:assert(r>g+8&&g>b+40);break;
            case 3:assert(r>g+35&&g>b+35);break;
            case 4:assert(b>g+30&&r>g+15);break;
            case 5:assert(g>r+55&&b>g-2);break;
            case 6:assert(std::abs(r-g)<=2&&g>b+8);break;
        }
        assert(std::memcmp(first.data,&sample,sizeof(sample))==0);
    }
    std::memcpy(first.data,scene.particles.data(),N*sizeof(Particle));
    render(0,true,false,N,7.8f,.8f*.1f,5,"matter-phase.ppm");
    std::cout<<"PASS source-curve phase colors for 11 physically tabulated states\n";
    // Cut plane through the center: remove wholly foreground samples,
    // retain the back sample, and clip a sphere that intersects the plane.
    Particle front{},back{};front.pos={-.8f,0,.55f,1};front.therm={.2f,.1f,300,0};back=front;back.pos={.8f,0,-.55f,1};
    std::array<Particle,2> pair{front,back};std::memcpy(first.data,pair.data(),sizeof(pair));
    double fullCenter=render(0,true,false,2,3,.2f,1),cutCenter=render(0,true,false,2,3,.2f,9);
    assert(cutCenter>fullCenter+45&&cutCenter>290);
    front.pos={0,0,.15f,1};std::memcpy(first.data,&front,sizeof(front));render(0,true,false,1,3,.2f,1);auto fullArea=lastFound;
    render(0,true,false,1,3,.2f,9);assert(lastFound<.85*fullArea&&lastFound>.45*fullArea);
    // A future shock at the later endpoint must not appear in an earlier
    // interpolated frame, even when rewinding. The actual timestamp lights
    // up the very same particle only after the recorded impulse occurs.
    Particle cold{};cold.pos.w=1;cold.therm={.2f,.1f,300,0};Particle hit=cold;hit.lastShockTime=1.02f;hit.shockHeat=.002f;
    std::memcpy(first.data,&cold,sizeof(cold));std::memcpy(second.data,&hit,sizeof(hit));
    auto centerSum=[&]{auto q=pixels+4*(H/2*W+W/2);return int(q[0])+int(q[1])+int(q[2]);};
    render(.5f,false,false,1,3,.2f,20,nullptr,0,1.0f);auto beforeShock=centerSum();
    render(1.f,false,false,1,3,.2f,20,nullptr,0,1.02f);auto atShock=centerSum();assert(atShock>beforeShock+80);
    render(.5f,false,false,1,3,.2f,20,nullptr,0,1.0f);assert(centerSum()==beforeShock);
    render(1.f,false,false,1,3,.2f,20,nullptr,0,1.10f);assert(centerSum()==beforeShock);
    std::cout<<"PASS cut plane, partial sphere section and replay shock chronology\n";
    std::memcpy(first.data,scene.particles.data(),N*sizeof(Particle));
    render(0,true,true,N,7.8f,.8f*.1f,8,"cut-open-surface.ppm");
    render(0,true,false,N,7.8f,.8f*.1f,13,"cut-open-phase.ppm");
    // Surface emission is from the actual EOS temperature; a camera
    // orbit changes sunlight direction relative to a cold object's face.
    Particle testMatter{};testMatter.pos.w=.0008f;
    float testRho=.2f;auto coldState=eos.rhoTemperature(Material::Rock,testRho,300.f);assert(coldState.inRange);
    testMatter.therm={testRho,coldState.pressure,coldState.temperature,0};
    std::memcpy(first.data,&testMatter,sizeof(testMatter));
    render(0,true,true,1,3,.2f,0,"cold-day.ppm");
    auto day=centerSum();std::vector<uint8_t> coldPicture(pixels,pixels+W*H*4);
    render(0,true,true,1,3,.2f,0,"cold-night.ppm",0,0,3.141592653589793f);
    auto night=centerSum();
    std::cout<<"Fixed world sun center RGB sums: day "<<day<<", night "<<night<<std::endl;
    assert(day>night+45);
    auto hotState=eos.rhoTemperature(Material::Rock,testRho,5800.f);assert(hotState.inRange);
    testMatter.therm={testRho,hotState.pressure,hotState.temperature,0};
    std::memcpy(first.data,&testMatter,sizeof(testMatter));
    render(0,true,true,1,3,.2f,0,"hot-emission-halo.ppm");
    auto hotDay=centerSum();uint32_t glowPixels=0;
    for(uint32_t i=0;i<W*H;i++){
        auto cold=coldPicture.data()+4*i;auto hot=pixels+4*i;
        if(cold[0]+cold[1]+cold[2]==0&&hot[0]+hot[1]+hot[2]>12)++glowPixels;
    }
    for(auto [x,y]:{std::pair{0u,0u},std::pair{W-1,0u},std::pair{0u,H-1},std::pair{W-1,H-1}}){auto q=pixels+4*(y*W+x);assert(q[0]+q[1]+q[2]==0);}
    assert(hotDay>day+50&&glowPixels>80);
    assert(std::memcmp(first.data,&testMatter,sizeof(testMatter))==0);
    std::cout<<"PASS thermal emission and bounded optical halo: "<<glowPixels<<" actual light-spread pixels beyond cold silhouette"<<std::endl;
    // Real low-pressure rock vapor. Overlapping samples add light instead
    // of replacing each other, and opaque cold matter blocks rear vapor.
    Particle gas{};gas.pos.w=.0008f;
    float gasRho=float(1./densityUnit);auto gasState=eos.rhoTemperature(Material::Rock,gasRho,7000.f);assert(gasState.inRange);
    gas.therm={gasRho,gasState.pressure,gasState.temperature,0};
    std::memcpy(first.data,&gas,sizeof(gas));render(0,true,false,1,3,.2f,5);
    auto gpix=pixels+4*(H/2*W+W/2);assert(gpix[1]>gpix[0]+55);
    render(0,true,true,1,3,.2f,0,"single-vapor.ppm");auto oneGas=centerSum();
    std::array<Particle,2> overlap{gas,gas};std::memcpy(first.data,overlap.data(),sizeof(overlap));
    render(0,true,true,2,3,.2f,0,"overlap-vapor.ppm");auto twoGas=centerSum();
    assert(oneGas>0&&twoGas>oneGas+5);
    Particle shield=testMatter;shield.therm={testRho,coldState.pressure,coldState.temperature,0};shield.pos.z=.4f;
    std::memcpy(first.data,&shield,sizeof(shield));render(0,true,true,1,3,.2f,0);auto shieldOnly=centerSum();
    gas.pos.z=-.4f;overlap={shield,gas};std::memcpy(first.data,overlap.data(),sizeof(overlap));
    render(0,true,true,2,3,.2f,0,"blocked-vapor.ppm");assert(centerSum()==shieldOnly);
    std::cout<<"PASS optical vapor contributions: single "<<oneGas<<", overlap "<<twoGas<<"; opaque foreground blocks rear vapor"<<std::endl;
    if(argc==9){
        // This optional file is captured only after executing the real
        // production compute impact; do not generate a fictional collision.
        std::ifstream cap(argv[8],std::ios::binary);assert(cap);
        float simulatedTime;uint32_t n;cap.read(reinterpret_cast<char*>(&simulatedTime),sizeof(simulatedTime));cap.read(reinterpret_cast<char*>(&n),sizeof(n));
        assert(n>0&&n<=N&&std::isfinite(simulatedTime)&&simulatedTime>0);
        std::vector<Particle> snapshot(n);cap.read(reinterpret_cast<char*>(snapshot.data()),n*sizeof(Particle));assert(cap);
        float extent=1.f;for(const auto& p:snapshot){assert(std::isfinite(p.pos.x)&&std::isfinite(p.pos.y)&&std::isfinite(p.pos.z));extent=std::max(extent,float(std::sqrt(dot(p.pos,p.pos))));}
        std::memcpy(first.data,snapshot.data(),n*sizeof(Particle));
        const float zoom=std::max(3.f,extent*2.4f),radius=.8f*std::cbrt(4.19f/float(n))*1.3f;
        render(0,true,true,n,zoom,radius,16,"actual-impact-surface.ppm",0,simulatedTime,0.1f,0.12f);
        render(0,true,false,n,zoom,radius,20,"actual-impact-bare.ppm",0,simulatedTime,0.1f,0.12f);
        render(0,true,true,n,zoom,radius,24,"actual-impact-cut.ppm",0,simulatedTime,0.1f,0.12f);
        assert(std::memcmp(first.data,snapshot.data(),n*sizeof(Particle))==0);
        std::cout<<"PASS rendered actual "<<n<<"-particle impact snapshot at "<<simulatedTime*805.468/60<<" simulated minutes"<<std::endl;
    }
    vkDestroyPipeline(device,guides,nullptr);vkDestroyShaderModule(device,gv,nullptr);vkDestroyShaderModule(device,gf,nullptr);vkDestroyPipelineLayout(device,guidePL,nullptr);vkDestroyDescriptorPool(device,guidePool,nullptr);vkDestroyDescriptorSetLayout(device,guideLayout,nullptr);
    std::cout<<"PASS surface reconstruction and exact replay with real staged ANEOS particles\n";
    vkDestroyPipeline(device,vapor,nullptr);vkDestroyPipeline(device,particles,nullptr);vkDestroyPipeline(device,composite,nullptr);vkDestroyShaderModule(device,sv,nullptr);vkDestroyShaderModule(device,sf,nullptr);
    vkDestroyPipelineLayout(device,surfacePL,nullptr);vkDestroyDescriptorPool(device,surfacePool,nullptr);vkDestroyDescriptorSetLayout(device,surfaceLayout,nullptr);vkDestroySampler(device,sampler,nullptr);
    for(auto image:{matter,depth}){vkDestroyImageView(device,image.view,nullptr);vkDestroyImage(device,image.im,nullptr);vkFreeMemory(device,image.mem,nullptr);}
    vkDestroyCommandPool(device,cmdpool,nullptr);vkDestroyPipeline(device,pipe,nullptr);vkDestroyShaderModule(device,vs,nullptr);vkDestroyShaderModule(device,fs,nullptr);vkDestroyPipelineLayout(device,layout,nullptr);vkDestroyDescriptorPool(device,pool,nullptr);vkDestroyDescriptorSetLayout(device,ds,nullptr);
    vkDestroyImageView(device,imageView,nullptr);vkDestroyImage(device,picture,nullptr);vkFreeMemory(device,imageMemory,nullptr);
    for(auto b:{first,second,readback,guideBuffer}){vkUnmapMemory(device,b.memory);vkDestroyBuffer(device,b.buffer,nullptr);vkFreeMemory(device,b.memory,nullptr);}
    vkDestroyDevice(device,nullptr);destroyDebug(instance,messenger,nullptr);vkDestroyInstance(instance,nullptr);assert(errors==0);
    std::cout<<"PASS actual replay shader endpoint interpolation, reverse/live return and unchanged particle buffers\n";
}
