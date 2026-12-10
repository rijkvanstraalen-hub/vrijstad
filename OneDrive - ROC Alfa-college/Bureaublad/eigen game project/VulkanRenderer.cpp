#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "VulkanRenderer.hpp"

#include <vulkan/vulkan.h>
#include <vulkan/vulkan_win32.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

namespace vrijstad {
namespace {
void Check(VkResult result,const char* operation) {
    if(result!=VK_SUCCESS) throw std::runtime_error(operation);
}

uint32_t FindMemoryType(VkPhysicalDevice gpu,uint32_t filter,VkMemoryPropertyFlags properties) {
    VkPhysicalDeviceMemoryProperties memory{};
    vkGetPhysicalDeviceMemoryProperties(gpu,&memory);
    for(uint32_t i=0;i<memory.memoryTypeCount;++i)
        if((filter&(1u<<i))&&(memory.memoryTypes[i].propertyFlags&properties)==properties) return i;
    throw std::runtime_error("No suitable Vulkan memory type");
}

std::vector<char> ReadBinary(const std::filesystem::path& path) {
    std::ifstream file(path,std::ios::binary|std::ios::ate);
    if(!file) throw std::runtime_error("Shader file could not be opened: "+path.string());
    const std::streamsize size=file.tellg();
    file.seekg(0);
    std::vector<char> bytes(static_cast<size_t>(size));
    if(!file.read(bytes.data(),size)) throw std::runtime_error("Shader file could not be read");
    return bytes;
}
}

struct VulkanRenderer::Data {
    HWND window{};
    HINSTANCE instance{};
    VkInstance vkInstance{};
    VkPhysicalDevice gpu{};
    VkDevice device{};
    VkQueue graphicsQueue{},presentQueue{};
    uint32_t graphicsFamily=UINT32_MAX,presentFamily=UINT32_MAX;
    VkSurfaceKHR surface{};
    VkSwapchainKHR swapchain{};
    VkFormat colorFormat=VK_FORMAT_B8G8R8A8_UNORM,depthFormat=VK_FORMAT_D32_SFLOAT;
    VkExtent2D extent{};
    std::vector<VkImage> images;
    std::vector<VkImageView> imageViews;
    std::vector<VkFramebuffer> framebuffers;
    std::vector<VkFence> imageFences;
    VkImage depthImage{};
    VkDeviceMemory depthMemory{};
    VkImageView depthView{};
    VkRenderPass renderPass{};
    VkPipelineLayout pipelineLayout{};
    VkPipeline pipeline{};
    VkCommandPool commandPool{};
    std::vector<VkCommandBuffer> commands;
    VkBuffer vertexBuffer{};
    VkDeviceMemory vertexMemory{};
    VkDeviceSize vertexCapacity=16u*1024u*1024u;
    static constexpr uint32_t FramesInFlight=2;
    std::array<VkSemaphore,FramesInFlight> imageAvailable{};
    std::vector<VkSemaphore> renderFinished;
    std::array<VkFence,FramesInFlight> frameFences{};
    uint32_t frameIndex{};
    bool resizePending{};

    void CreateInstance();
    void CreateDevice();
    void CreateSwapchain();
    void CreatePipeline();
    void CreateCommandsAndSync();
    void CreateVertexBuffer();
    void DestroySwapchain();
    void RecreateSwapchain();
    void Draw(const RenderFrame& frame);
    void Shutdown();
    VkShaderModule LoadShader(const char* name);
};

VulkanRenderer::VulkanRenderer():data_(new Data) {}
VulkanRenderer::~VulkanRenderer(){Shutdown();delete data_;}

void VulkanRenderer::Initialize(HWND window,HINSTANCE instance) {
    data_->window=window;
    data_->instance=instance;
    data_->CreateInstance();
    data_->CreateDevice();
    data_->CreateSwapchain();
    data_->CreatePipeline();
    data_->CreateVertexBuffer();
    data_->CreateCommandsAndSync();
}

void VulkanRenderer::Draw(const RenderFrame& frame){data_->Draw(frame);}
void VulkanRenderer::NotifyResize(){data_->resizePending=true;}
void VulkanRenderer::Shutdown(){if(data_)data_->Shutdown();}

void VulkanRenderer::Data::CreateInstance() {
    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.pApplicationName="Vrijstad";
    app.applicationVersion=VK_MAKE_API_VERSION(0,1,0,0);
    app.pEngineName="Vrijstad Vulkan Renderer";
    app.engineVersion=VK_MAKE_API_VERSION(0,1,0,0);
    app.apiVersion=VK_API_VERSION_1_4;
    const char* required[]{VK_KHR_SURFACE_EXTENSION_NAME,VK_KHR_WIN32_SURFACE_EXTENSION_NAME};
    uint32_t count=0;
    Check(vkEnumerateInstanceExtensionProperties(nullptr,&count,nullptr),"Enumerate instance extensions");
    std::vector<VkExtensionProperties> available(count);
    Check(vkEnumerateInstanceExtensionProperties(nullptr,&count,available.data()),"Read instance extensions");
    for(const char* name:required)
        if(std::none_of(available.begin(),available.end(),[&](const auto& extension){
            return std::string(extension.extensionName)==name;
        })) throw std::runtime_error(std::string("Required Vulkan instance extension unavailable: ")+name);
    VkInstanceCreateInfo info{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    info.pApplicationInfo=&app;
    info.enabledExtensionCount=2;
    info.ppEnabledExtensionNames=required;
    Check(vkCreateInstance(&info,nullptr,&vkInstance),"Create Vulkan 1.4 instance");
}

void VulkanRenderer::Data::CreateDevice() {
    VkWin32SurfaceCreateInfoKHR surfaceInfo{VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR};
    surfaceInfo.hinstance=instance;
    surfaceInfo.hwnd=window;
    auto createSurface=reinterpret_cast<PFN_vkCreateWin32SurfaceKHR>(
        vkGetInstanceProcAddr(vkInstance,"vkCreateWin32SurfaceKHR"));
    if(!createSurface) throw std::runtime_error("VK_KHR_win32_surface entry point unavailable");
    Check(createSurface(vkInstance,&surfaceInfo,nullptr,&surface),"Create Win32 Vulkan surface");

    uint32_t gpuCount=0;
    Check(vkEnumeratePhysicalDevices(vkInstance,&gpuCount,nullptr),"Enumerate Vulkan GPUs");
    std::vector<VkPhysicalDevice> devices(gpuCount);
    Check(vkEnumeratePhysicalDevices(vkInstance,&gpuCount,devices.data()),"Read Vulkan GPUs");
    if(devices.empty()) throw std::runtime_error("No Vulkan-compatible GPU found");

    for(VkPhysicalDevice candidate:devices) {
        uint32_t queueCount=0;
        vkGetPhysicalDeviceQueueFamilyProperties(candidate,&queueCount,nullptr);
        std::vector<VkQueueFamilyProperties> queues(queueCount);
        vkGetPhysicalDeviceQueueFamilyProperties(candidate,&queueCount,queues.data());
        uint32_t graphics=UINT32_MAX,present=UINT32_MAX;
        for(uint32_t i=0;i<queueCount;++i) {
            if((queues[i].queueFlags&VK_QUEUE_GRAPHICS_BIT)&&graphics==UINT32_MAX) graphics=i;
            VkBool32 supported=VK_FALSE;
            vkGetPhysicalDeviceSurfaceSupportKHR(candidate,i,surface,&supported);
            if(supported&&present==UINT32_MAX) present=i;
        }
        if(graphics==UINT32_MAX||present==UINT32_MAX) continue;
        uint32_t extensionCount=0;
        vkEnumerateDeviceExtensionProperties(candidate,nullptr,&extensionCount,nullptr);
        std::vector<VkExtensionProperties> extensions(extensionCount);
        vkEnumerateDeviceExtensionProperties(candidate,nullptr,&extensionCount,extensions.data());
        if(std::none_of(extensions.begin(),extensions.end(),[](const auto& extension){
            return std::string(extension.extensionName)==VK_KHR_SWAPCHAIN_EXTENSION_NAME;
        })) continue;
        gpu=candidate;
        graphicsFamily=graphics;
        presentFamily=present;
        break;
    }
    if(!gpu) throw std::runtime_error("No GPU supports graphics, presentation and VK_KHR_swapchain");

    std::vector<uint32_t> familyIndices{graphicsFamily};
    if(presentFamily!=graphicsFamily) familyIndices.push_back(presentFamily);
    const float priority=1.0f;
    std::vector<VkDeviceQueueCreateInfo> queues;
    for(uint32_t family:familyIndices) {
        VkDeviceQueueCreateInfo queue{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
        queue.queueFamilyIndex=family;
        queue.queueCount=1;
        queue.pQueuePriorities=&priority;
        queues.push_back(queue);
    }
    const char* deviceExtensions[]{VK_KHR_SWAPCHAIN_EXTENSION_NAME};
    VkDeviceCreateInfo info{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
    info.queueCreateInfoCount=static_cast<uint32_t>(queues.size());
    info.pQueueCreateInfos=queues.data();
    info.enabledExtensionCount=1;
    info.ppEnabledExtensionNames=deviceExtensions;
    Check(vkCreateDevice(gpu,&info,nullptr,&device),"Create Vulkan logical device");
    vkGetDeviceQueue(device,graphicsFamily,0,&graphicsQueue);
    vkGetDeviceQueue(device,presentFamily,0,&presentQueue);
}

void VulkanRenderer::Data::DestroySwapchain() {
    if(!device) return;
    vkDeviceWaitIdle(device);
    for(VkFramebuffer framebuffer:framebuffers) vkDestroyFramebuffer(device,framebuffer,nullptr);
    framebuffers.clear();
    for(VkImageView view:imageViews) vkDestroyImageView(device,view,nullptr);
    imageViews.clear();
    if(depthView) vkDestroyImageView(device,depthView,nullptr);
    if(depthImage) vkDestroyImage(device,depthImage,nullptr);
    if(depthMemory) vkFreeMemory(device,depthMemory,nullptr);
    depthView=VK_NULL_HANDLE;depthImage=VK_NULL_HANDLE;depthMemory=VK_NULL_HANDLE;
    if(swapchain) vkDestroySwapchainKHR(device,swapchain,nullptr);
    swapchain=VK_NULL_HANDLE;
    images.clear();
    imageFences.clear();
}

void VulkanRenderer::Data::CreateSwapchain() {
    DestroySwapchain();
    RECT client{};
    GetClientRect(window,&client);
    VkSurfaceCapabilitiesKHR capabilities{};
    Check(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(gpu,surface,&capabilities),"Get surface capabilities");
    if(capabilities.currentExtent.width!=UINT32_MAX) extent=capabilities.currentExtent;
    else {
        extent.width=std::clamp(static_cast<uint32_t>(std::max(1L,client.right-client.left)),
                                capabilities.minImageExtent.width,capabilities.maxImageExtent.width);
        extent.height=std::clamp(static_cast<uint32_t>(std::max(1L,client.bottom-client.top)),
                                 capabilities.minImageExtent.height,capabilities.maxImageExtent.height);
    }

    uint32_t formatCount=0;
    vkGetPhysicalDeviceSurfaceFormatsKHR(gpu,surface,&formatCount,nullptr);
    std::vector<VkSurfaceFormatKHR> formats(formatCount);
    vkGetPhysicalDeviceSurfaceFormatsKHR(gpu,surface,&formatCount,formats.data());
    if(formats.empty()) throw std::runtime_error("No Vulkan surface formats available");
    VkSurfaceFormatKHR selected=formats.front();
    for(const auto& format:formats)
        if(format.format==VK_FORMAT_B8G8R8A8_UNORM&&format.colorSpace==VK_COLOR_SPACE_SRGB_NONLINEAR_KHR) {
            selected=format;break;
        }
    colorFormat=selected.format;

    VkSwapchainCreateInfoKHR swapInfo{VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};
    swapInfo.surface=surface;
    swapInfo.minImageCount=std::max(2u,capabilities.minImageCount);
    if(capabilities.maxImageCount) swapInfo.minImageCount=std::min(swapInfo.minImageCount,capabilities.maxImageCount);
    swapInfo.imageFormat=colorFormat;
    swapInfo.imageColorSpace=selected.colorSpace;
    swapInfo.imageExtent=extent;
    swapInfo.imageArrayLayers=1;
    swapInfo.imageUsage=VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    const uint32_t queueFamilies[]{graphicsFamily,presentFamily};
    if(graphicsFamily!=presentFamily) {
        swapInfo.imageSharingMode=VK_SHARING_MODE_CONCURRENT;
        swapInfo.queueFamilyIndexCount=2;
        swapInfo.pQueueFamilyIndices=queueFamilies;
    } else {
        swapInfo.imageSharingMode=VK_SHARING_MODE_EXCLUSIVE;
    }
    swapInfo.preTransform=capabilities.currentTransform;
    swapInfo.compositeAlpha=VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    swapInfo.presentMode=VK_PRESENT_MODE_FIFO_KHR;
    swapInfo.clipped=VK_TRUE;
    Check(vkCreateSwapchainKHR(device,&swapInfo,nullptr,&swapchain),"Create Vulkan swapchain");

    uint32_t imageCount=0;
    vkGetSwapchainImagesKHR(device,swapchain,&imageCount,nullptr);
    images.resize(imageCount);
    vkGetSwapchainImagesKHR(device,swapchain,&imageCount,images.data());
    imageViews.resize(imageCount);
    for(uint32_t i=0;i<imageCount;++i) {
        VkImageViewCreateInfo view{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        view.image=images[i];view.viewType=VK_IMAGE_VIEW_TYPE_2D;view.format=colorFormat;
        view.subresourceRange.aspectMask=VK_IMAGE_ASPECT_COLOR_BIT;
        view.subresourceRange.levelCount=1;view.subresourceRange.layerCount=1;
        Check(vkCreateImageView(device,&view,nullptr,&imageViews[i]),"Create swapchain image view");
    }

    VkFormat candidates[]{VK_FORMAT_D32_SFLOAT,VK_FORMAT_D24_UNORM_S8_UINT};
    bool foundDepth=false;
    for(VkFormat candidate:candidates) {
        VkFormatProperties properties{};
        vkGetPhysicalDeviceFormatProperties(gpu,candidate,&properties);
        if(properties.optimalTilingFeatures&VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT) {
            depthFormat=candidate;foundDepth=true;break;
        }
    }
    if(!foundDepth) throw std::runtime_error("GPU does not support a depth attachment format");
    VkImageCreateInfo image{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    image.imageType=VK_IMAGE_TYPE_2D;image.format=depthFormat;
    image.extent={extent.width,extent.height,1};image.mipLevels=1;image.arrayLayers=1;
    image.samples=VK_SAMPLE_COUNT_1_BIT;image.tiling=VK_IMAGE_TILING_OPTIMAL;
    image.usage=VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
    Check(vkCreateImage(device,&image,nullptr,&depthImage),"Create depth image");
    VkMemoryRequirements requirements{};
    vkGetImageMemoryRequirements(device,depthImage,&requirements);
    VkMemoryAllocateInfo allocation{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    allocation.allocationSize=requirements.size;
    allocation.memoryTypeIndex=FindMemoryType(gpu,requirements.memoryTypeBits,VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    Check(vkAllocateMemory(device,&allocation,nullptr,&depthMemory),"Allocate depth image memory");
    Check(vkBindImageMemory(device,depthImage,depthMemory,0),"Bind depth image memory");
    VkImageViewCreateInfo depthViewInfo{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    depthViewInfo.image=depthImage;depthViewInfo.viewType=VK_IMAGE_VIEW_TYPE_2D;depthViewInfo.format=depthFormat;
    depthViewInfo.subresourceRange.aspectMask=VK_IMAGE_ASPECT_DEPTH_BIT;
    depthViewInfo.subresourceRange.levelCount=1;depthViewInfo.subresourceRange.layerCount=1;
    Check(vkCreateImageView(device,&depthViewInfo,nullptr,&depthView),"Create depth image view");

    VkAttachmentDescription attachments[2]{};
    attachments[0].format=colorFormat;attachments[0].samples=VK_SAMPLE_COUNT_1_BIT;
    attachments[0].loadOp=VK_ATTACHMENT_LOAD_OP_CLEAR;attachments[0].storeOp=VK_ATTACHMENT_STORE_OP_STORE;
    attachments[0].finalLayout=VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
    attachments[1].format=depthFormat;attachments[1].samples=VK_SAMPLE_COUNT_1_BIT;
    attachments[1].loadOp=VK_ATTACHMENT_LOAD_OP_CLEAR;attachments[1].storeOp=VK_ATTACHMENT_STORE_OP_DONT_CARE;
    attachments[1].stencilLoadOp=VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    attachments[1].stencilStoreOp=VK_ATTACHMENT_STORE_OP_DONT_CARE;
    attachments[1].finalLayout=VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    VkAttachmentReference color{0,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    VkAttachmentReference depth{1,VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
    VkSubpassDescription subpass{};
    subpass.pipelineBindPoint=VK_PIPELINE_BIND_POINT_GRAPHICS;
    subpass.colorAttachmentCount=1;subpass.pColorAttachments=&color;subpass.pDepthStencilAttachment=&depth;
    VkSubpassDependency dependency{};
    dependency.srcSubpass=VK_SUBPASS_EXTERNAL;dependency.dstSubpass=0;
    dependency.srcStageMask=VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT|VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT;
    dependency.dstStageMask=dependency.srcStageMask;
    dependency.dstAccessMask=VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT|VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
    VkRenderPassCreateInfo pass{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
    pass.attachmentCount=2;pass.pAttachments=attachments;pass.subpassCount=1;pass.pSubpasses=&subpass;
    pass.dependencyCount=1;pass.pDependencies=&dependency;
    if(renderPass) vkDestroyRenderPass(device,renderPass,nullptr);
    Check(vkCreateRenderPass(device,&pass,nullptr,&renderPass),"Create render pass");

    framebuffers.resize(imageCount);
    for(uint32_t i=0;i<imageCount;++i) {
        VkImageView views[]{imageViews[i],depthView};
        VkFramebufferCreateInfo framebuffer{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
        framebuffer.renderPass=renderPass;framebuffer.attachmentCount=2;framebuffer.pAttachments=views;
        framebuffer.width=extent.width;framebuffer.height=extent.height;framebuffer.layers=1;
        Check(vkCreateFramebuffer(device,&framebuffer,nullptr,&framebuffers[i]),"Create framebuffer");
    }
    imageFences.assign(imageCount,VK_NULL_HANDLE);
}

VkShaderModule VulkanRenderer::Data::LoadShader(const char* name) {
    std::array<wchar_t,32768> executable{};
    const DWORD length=GetModuleFileNameW(nullptr,executable.data(),static_cast<DWORD>(executable.size()));
    if(length==0||length>=executable.size()) throw std::runtime_error("Cannot locate executable for shader loading");
    const std::filesystem::path binary(executable.data());
    const std::filesystem::path relative=std::filesystem::path(L"shaders")/(std::string(name)+".spv");
    std::vector<std::filesystem::path> candidates{
        std::filesystem::current_path()/relative,
        binary.parent_path()/relative,
        binary.parent_path().parent_path()/relative
    };
    std::filesystem::path shaderPath;
    for(const auto& candidate:candidates) if(std::filesystem::exists(candidate)) {shaderPath=candidate;break;}
    if(shaderPath.empty()) throw std::runtime_error("Could not find shader binaries in the working or project directory");
    const auto code=ReadBinary(shaderPath);
    VkShaderModuleCreateInfo info{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    info.codeSize=code.size();
    info.pCode=reinterpret_cast<const uint32_t*>(code.data());
    VkShaderModule module{};
    Check(vkCreateShaderModule(device,&info,nullptr,&module),"Create shader module");
    return module;
}

void VulkanRenderer::Data::CreatePipeline() {
    VkShaderModule vertex=LoadShader("basic.vert");
    VkShaderModule fragment=LoadShader("basic.frag");
    VkPipelineShaderStageCreateInfo stages[2]{};
    stages[0].sType=VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[0].stage=VK_SHADER_STAGE_VERTEX_BIT;stages[0].module=vertex;stages[0].pName="main";
    stages[1].sType=VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[1].stage=VK_SHADER_STAGE_FRAGMENT_BIT;stages[1].module=fragment;stages[1].pName="main";
    VkVertexInputBindingDescription binding{0,sizeof(Vertex),VK_VERTEX_INPUT_RATE_VERTEX};
    VkVertexInputAttributeDescription attributes[2]{
        {0,0,VK_FORMAT_R32G32B32_SFLOAT,static_cast<uint32_t>(offsetof(Vertex,x))},
        {1,0,VK_FORMAT_R32G32B32A32_SFLOAT,static_cast<uint32_t>(offsetof(Vertex,r))}
    };
    VkPipelineVertexInputStateCreateInfo vertexInput{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    vertexInput.vertexBindingDescriptionCount=1;vertexInput.pVertexBindingDescriptions=&binding;
    vertexInput.vertexAttributeDescriptionCount=2;vertexInput.pVertexAttributeDescriptions=attributes;
    VkPipelineInputAssemblyStateCreateInfo assembly{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
    assembly.topology=VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    VkViewport viewport{0,0,static_cast<float>(extent.width),static_cast<float>(extent.height),0,1};
    VkRect2D scissor{{0,0},extent};
    VkPipelineViewportStateCreateInfo viewportState{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
    viewportState.viewportCount=1;viewportState.pViewports=&viewport;
    viewportState.scissorCount=1;viewportState.pScissors=&scissor;
    VkPipelineRasterizationStateCreateInfo raster{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
    raster.polygonMode=VK_POLYGON_MODE_FILL;raster.cullMode=VK_CULL_MODE_NONE;raster.lineWidth=1.0f;
    VkPipelineMultisampleStateCreateInfo multisample{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
    multisample.rasterizationSamples=VK_SAMPLE_COUNT_1_BIT;
    VkPipelineDepthStencilStateCreateInfo depth{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
    depth.depthTestEnable=VK_TRUE;depth.depthWriteEnable=VK_TRUE;depth.depthCompareOp=VK_COMPARE_OP_LESS_OR_EQUAL;
    VkPipelineColorBlendAttachmentState blendAttachment{};
    blendAttachment.colorWriteMask=VK_COLOR_COMPONENT_R_BIT|VK_COLOR_COMPONENT_G_BIT|
                                    VK_COLOR_COMPONENT_B_BIT|VK_COLOR_COMPONENT_A_BIT;
    VkPipelineColorBlendStateCreateInfo blend{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
    blend.attachmentCount=1;blend.pAttachments=&blendAttachment;
    VkPushConstantRange push{};
    push.stageFlags=VK_SHADER_STAGE_VERTEX_BIT;push.size=sizeof(Matrix4);
    VkPipelineLayoutCreateInfo layoutInfo{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    layoutInfo.pushConstantRangeCount=1;layoutInfo.pPushConstantRanges=&push;
    if(pipelineLayout) vkDestroyPipelineLayout(device,pipelineLayout,nullptr);
    Check(vkCreatePipelineLayout(device,&layoutInfo,nullptr,&pipelineLayout),"Create pipeline layout");
    VkGraphicsPipelineCreateInfo pipelineInfo{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
    pipelineInfo.stageCount=2;pipelineInfo.pStages=stages;
    pipelineInfo.pVertexInputState=&vertexInput;pipelineInfo.pInputAssemblyState=&assembly;
    pipelineInfo.pViewportState=&viewportState;pipelineInfo.pRasterizationState=&raster;
    pipelineInfo.pMultisampleState=&multisample;pipelineInfo.pDepthStencilState=&depth;
    pipelineInfo.pColorBlendState=&blend;pipelineInfo.layout=pipelineLayout;pipelineInfo.renderPass=renderPass;
    Check(vkCreateGraphicsPipelines(device,VK_NULL_HANDLE,1,&pipelineInfo,nullptr,&pipeline),"Create graphics pipeline");
    vkDestroyShaderModule(device,vertex,nullptr);
    vkDestroyShaderModule(device,fragment,nullptr);
}

void VulkanRenderer::Data::CreateVertexBuffer() {
    VkBufferCreateInfo buffer{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    buffer.size=vertexCapacity;buffer.usage=VK_BUFFER_USAGE_VERTEX_BUFFER_BIT;
    Check(vkCreateBuffer(device,&buffer,nullptr,&vertexBuffer),"Create vertex buffer");
    VkMemoryRequirements requirements{};
    vkGetBufferMemoryRequirements(device,vertexBuffer,&requirements);
    VkMemoryAllocateInfo allocation{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    allocation.allocationSize=requirements.size;
    allocation.memoryTypeIndex=FindMemoryType(gpu,requirements.memoryTypeBits,
        VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    Check(vkAllocateMemory(device,&allocation,nullptr,&vertexMemory),"Allocate vertex buffer memory");
    Check(vkBindBufferMemory(device,vertexBuffer,vertexMemory,0),"Bind vertex buffer memory");
}

void VulkanRenderer::Data::CreateCommandsAndSync() {
    VkCommandPoolCreateInfo pool{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    pool.queueFamilyIndex=graphicsFamily;pool.flags=VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    Check(vkCreateCommandPool(device,&pool,nullptr,&commandPool),"Create command pool");
    commands.resize(images.size());
    VkCommandBufferAllocateInfo allocation{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    allocation.commandPool=commandPool;allocation.level=VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    allocation.commandBufferCount=static_cast<uint32_t>(commands.size());
    Check(vkAllocateCommandBuffers(device,&allocation,commands.data()),"Allocate command buffers");
    renderFinished.resize(images.size());
    VkSemaphoreCreateInfo semaphore{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
    VkFenceCreateInfo fence{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};fence.flags=VK_FENCE_CREATE_SIGNALED_BIT;
    for(uint32_t i=0;i<FramesInFlight;++i) {
        Check(vkCreateSemaphore(device,&semaphore,nullptr,&imageAvailable[i]),"Create acquire semaphore");
        Check(vkCreateFence(device,&fence,nullptr,&frameFences[i]),"Create frame fence");
    }
    for(VkSemaphore& presentSemaphore:renderFinished)
        Check(vkCreateSemaphore(device,&semaphore,nullptr,&presentSemaphore),"Create present semaphore");
}

void VulkanRenderer::Data::RecreateSwapchain() {
    RECT client{};
    GetClientRect(window,&client);
    if(client.right<=client.left||client.bottom<=client.top) return;
    Check(vkDeviceWaitIdle(device),"Wait for device before swapchain recreation");
    if(pipeline) vkDestroyPipeline(device,pipeline,nullptr);
    pipeline=VK_NULL_HANDLE;
    if(pipelineLayout) vkDestroyPipelineLayout(device,pipelineLayout,nullptr);
    pipelineLayout=VK_NULL_HANDLE;
    if(commandPool) vkDestroyCommandPool(device,commandPool,nullptr);
    commandPool=VK_NULL_HANDLE;
    commands.clear();
    for(auto semaphore:imageAvailable) if(semaphore) vkDestroySemaphore(device,semaphore,nullptr);
    imageAvailable={};
    for(auto semaphore:renderFinished) if(semaphore) vkDestroySemaphore(device,semaphore,nullptr);
    renderFinished.clear();
    for(auto fence:frameFences) if(fence) vkDestroyFence(device,fence,nullptr);
    frameFences={};
    DestroySwapchain();
    CreateSwapchain();
    CreatePipeline();
    CreateCommandsAndSync();
    resizePending=false;
}

void VulkanRenderer::Data::Draw(const RenderFrame& frame) {
    if(IsIconic(window)) return;
    if(resizePending) {RecreateSwapchain();return;}
    if(frame.vertices.size()*sizeof(Vertex)>vertexCapacity)
        throw std::runtime_error("Scene vertex data exceeds the Vulkan upload buffer");

    const uint32_t current=frameIndex%FramesInFlight;
    Check(vkWaitForFences(device,1,&frameFences[current],VK_TRUE,UINT64_MAX),"Wait for frame fence");
    uint32_t imageIndex=0;
    const VkResult acquired=vkAcquireNextImageKHR(device,swapchain,UINT64_MAX,
                                                   imageAvailable[current],VK_NULL_HANDLE,&imageIndex);
    if(acquired==VK_ERROR_OUT_OF_DATE_KHR) {resizePending=true;return;}
    if(acquired!=VK_SUCCESS&&acquired!=VK_SUBOPTIMAL_KHR) Check(acquired,"Acquire swapchain image");
    if(imageFences[imageIndex]!=VK_NULL_HANDLE)
        Check(vkWaitForFences(device,1,&imageFences[imageIndex],VK_TRUE,UINT64_MAX),"Wait for swapchain image");
    imageFences[imageIndex]=frameFences[current];
    Check(vkResetFences(device,1,&frameFences[current]),"Reset frame fence");

    void* mapped=nullptr;
    Check(vkMapMemory(device,vertexMemory,0,frame.vertices.size()*sizeof(Vertex),0,&mapped),"Map vertex buffer");
    std::memcpy(mapped,frame.vertices.data(),frame.vertices.size()*sizeof(Vertex));
    vkUnmapMemory(device,vertexMemory);

    VkCommandBuffer command=commands[imageIndex];
    Check(vkResetCommandBuffer(command,0),"Reset command buffer");
    VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    Check(vkBeginCommandBuffer(command,&begin),"Begin command buffer");
    VkClearValue clear[2]{};
    clear[0].color={{0.60f,0.77f,0.86f,1.0f}};
    clear[1].depthStencil={1.0f,0};
    VkRenderPassBeginInfo pass{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
    pass.renderPass=renderPass;pass.framebuffer=framebuffers[imageIndex];
    pass.renderArea={{0,0},extent};pass.clearValueCount=2;pass.pClearValues=clear;
    vkCmdBeginRenderPass(command,&pass,VK_SUBPASS_CONTENTS_INLINE);
    vkCmdBindPipeline(command,VK_PIPELINE_BIND_POINT_GRAPHICS,pipeline);
    VkDeviceSize offset=0;
    vkCmdBindVertexBuffers(command,0,1,&vertexBuffer,&offset);
    vkCmdPushConstants(command,pipelineLayout,VK_SHADER_STAGE_VERTEX_BIT,0,sizeof(Matrix4),&frame.viewProjection);
    if(frame.worldVertexCount) vkCmdDraw(command,frame.worldVertexCount,1,0,0);
    const Matrix4 identity{{1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1}};
    vkCmdPushConstants(command,pipelineLayout,VK_SHADER_STAGE_VERTEX_BIT,0,sizeof(Matrix4),&identity);
    if(frame.vertices.size()>frame.worldVertexCount)
        vkCmdDraw(command,static_cast<uint32_t>(frame.vertices.size()-frame.worldVertexCount),1,
                  frame.worldVertexCount,0);
    vkCmdEndRenderPass(command);
    Check(vkEndCommandBuffer(command),"End command buffer");

    const VkPipelineStageFlags waitStage=VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    submit.waitSemaphoreCount=1;submit.pWaitSemaphores=&imageAvailable[current];
    submit.pWaitDstStageMask=&waitStage;submit.commandBufferCount=1;submit.pCommandBuffers=&command;
    submit.signalSemaphoreCount=1;submit.pSignalSemaphores=&renderFinished[imageIndex];
    Check(vkQueueSubmit(graphicsQueue,1,&submit,frameFences[current]),"Submit graphics frame");
    VkPresentInfoKHR presentInfo{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
    presentInfo.waitSemaphoreCount=1;presentInfo.pWaitSemaphores=&renderFinished[imageIndex];
    presentInfo.swapchainCount=1;presentInfo.pSwapchains=&swapchain;presentInfo.pImageIndices=&imageIndex;
    const VkResult presented=vkQueuePresentKHR(presentQueue,&presentInfo);
    if(presented==VK_ERROR_OUT_OF_DATE_KHR||presented==VK_SUBOPTIMAL_KHR||acquired==VK_SUBOPTIMAL_KHR)
        resizePending=true;
    else Check(presented,"Present frame");
    ++frameIndex;
}

void VulkanRenderer::Data::Shutdown() {
    if(!device&&!vkInstance) return;
    if(device) vkDeviceWaitIdle(device);
    for(auto semaphore:imageAvailable) if(semaphore) vkDestroySemaphore(device,semaphore,nullptr);
    for(auto semaphore:renderFinished) if(semaphore) vkDestroySemaphore(device,semaphore,nullptr);
    for(auto fence:frameFences) if(fence) vkDestroyFence(device,fence,nullptr);
    if(commandPool) vkDestroyCommandPool(device,commandPool,nullptr);
    commandPool=VK_NULL_HANDLE;
    if(vertexBuffer) vkDestroyBuffer(device,vertexBuffer,nullptr);
    if(vertexMemory) vkFreeMemory(device,vertexMemory,nullptr);
    vertexBuffer=VK_NULL_HANDLE;vertexMemory=VK_NULL_HANDLE;
    if(pipeline) vkDestroyPipeline(device,pipeline,nullptr);
    if(pipelineLayout) vkDestroyPipelineLayout(device,pipelineLayout,nullptr);
    pipeline=VK_NULL_HANDLE;pipelineLayout=VK_NULL_HANDLE;
    DestroySwapchain();
    if(renderPass) vkDestroyRenderPass(device,renderPass,nullptr);
    renderPass=VK_NULL_HANDLE;
    if(device) vkDestroyDevice(device,nullptr);
    if(surface) vkDestroySurfaceKHR(vkInstance,surface,nullptr);
    if(vkInstance) vkDestroyInstance(vkInstance,nullptr);
    device=VK_NULL_HANDLE;vkInstance=VK_NULL_HANDLE;surface=VK_NULL_HANDLE;
    imageAvailable={};frameFences={};renderFinished.clear();
}

}
