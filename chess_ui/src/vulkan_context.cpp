#include "vulkan_context.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>

#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>

namespace ui
{

void check_vk_result(VkResult err)
{
    if (err == VK_SUCCESS)
        return;
    std::fprintf(stderr, "[vulkan] Error: VkResult = %d\n", err);
    if (err < 0)
        std::abort();
}

namespace
{

bool has_extension(const std::vector<VkExtensionProperties>& props, const char* name)
{
    for (const auto& p : props)
        if (std::strcmp(p.extensionName, name) == 0)
            return true;
    return false;
}

bool has_layer(const char* name)
{
    uint32_t count = 0;
    vkEnumerateInstanceLayerProperties(&count, nullptr);
    std::vector<VkLayerProperties> layers(count);
    vkEnumerateInstanceLayerProperties(&count, layers.data());
    for (const auto& l : layers)
        if (std::strcmp(l.layerName, name) == 0)
            return true;
    return false;
}

VKAPI_ATTR VkBool32 VKAPI_CALL debug_callback(VkDebugUtilsMessageSeverityFlagBitsEXT severity,
                                              VkDebugUtilsMessageTypeFlagsEXT /*type*/,
                                              const VkDebugUtilsMessengerCallbackDataEXT* data, void* /*user*/)
{
    if (severity >= VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT)
        std::fprintf(stderr, "[vulkan] %s\n", data->pMessage);
    return VK_FALSE;
}

} // namespace

VulkanContext::~VulkanContext()
{
    shutdown();
}

bool VulkanContext::init(SDL_Window* window, bool validation)
{
    try
    {
        create_instance(window, validation);
        select_device();
        create_device();
        create_descriptor_pool();
        create_window(window);
    }
    catch (const std::exception& e)
    {
        std::fprintf(stderr, "[vulkan] %s\n", e.what());
        return false;
    }
    initialised_ = true;
    return true;
}

void VulkanContext::create_instance(SDL_Window* /*window*/, bool validation)
{
    uint32_t sdl_count = 0;
    const char* const* sdl_extensions = SDL_Vulkan_GetInstanceExtensions(&sdl_count);
    std::vector<const char*> extensions(sdl_extensions, sdl_extensions + sdl_count);

    uint32_t count = 0;
    vkEnumerateInstanceExtensionProperties(nullptr, &count, nullptr);
    std::vector<VkExtensionProperties> props(count);
    vkEnumerateInstanceExtensionProperties(nullptr, &count, props.data());

    VkInstanceCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;

    if (has_extension(props, VK_KHR_GET_PHYSICAL_DEVICE_PROPERTIES_2_EXTENSION_NAME))
        extensions.push_back(VK_KHR_GET_PHYSICAL_DEVICE_PROPERTIES_2_EXTENSION_NAME);
#ifdef VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME
    if (has_extension(props, VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME))
    {
        extensions.push_back(VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME);
        info.flags |= VK_INSTANCE_CREATE_ENUMERATE_PORTABILITY_BIT_KHR;
    }
#endif

    const char* validation_layer = "VK_LAYER_KHRONOS_validation";
    const bool use_validation =
        validation && has_layer(validation_layer) && has_extension(props, VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
    if (validation && !use_validation)
        std::fprintf(stderr, "[vulkan] validation layer requested but not available\n");
    if (use_validation)
    {
        info.enabledLayerCount = 1;
        info.ppEnabledLayerNames = &validation_layer;
        extensions.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
    }

    VkApplicationInfo app{};
    app.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
    app.pApplicationName = "chess";
    app.apiVersion = VK_API_VERSION_1_1;
    info.pApplicationInfo = &app;
    info.enabledExtensionCount = static_cast<uint32_t>(extensions.size());
    info.ppEnabledExtensionNames = extensions.data();
    if (vkCreateInstance(&info, nullptr, &instance_) != VK_SUCCESS)
        throw std::runtime_error("vkCreateInstance failed");

    if (use_validation)
    {
        auto create = reinterpret_cast<PFN_vkCreateDebugUtilsMessengerEXT>(
            vkGetInstanceProcAddr(instance_, "vkCreateDebugUtilsMessengerEXT"));
        VkDebugUtilsMessengerCreateInfoEXT dbg{};
        dbg.sType = VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT;
        dbg.messageSeverity =
            VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
        dbg.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT |
                          VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;
        dbg.pfnUserCallback = debug_callback;
        if (create)
            check_vk_result(create(instance_, &dbg, nullptr, &debug_messenger_));
    }
}

void VulkanContext::select_device()
{
    physical_device_ = ImGui_ImplVulkanH_SelectPhysicalDevice(instance_);
    if (physical_device_ == VK_NULL_HANDLE)
        throw std::runtime_error("no Vulkan capable GPU found");
    queue_family_ = ImGui_ImplVulkanH_SelectQueueFamilyIndex(physical_device_);
    if (queue_family_ == static_cast<uint32_t>(-1))
        throw std::runtime_error("no graphics queue family found");
}

void VulkanContext::create_device()
{
    std::vector<const char*> extensions = {VK_KHR_SWAPCHAIN_EXTENSION_NAME};

    uint32_t count = 0;
    vkEnumerateDeviceExtensionProperties(physical_device_, nullptr, &count, nullptr);
    std::vector<VkExtensionProperties> props(count);
    vkEnumerateDeviceExtensionProperties(physical_device_, nullptr, &count, props.data());
#ifdef VK_KHR_PORTABILITY_SUBSET_EXTENSION_NAME
    if (has_extension(props, VK_KHR_PORTABILITY_SUBSET_EXTENSION_NAME))
        extensions.push_back(VK_KHR_PORTABILITY_SUBSET_EXTENSION_NAME);
#endif

    const float priority = 1.0f;
    VkDeviceQueueCreateInfo queue_info{};
    queue_info.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
    queue_info.queueFamilyIndex = queue_family_;
    queue_info.queueCount = 1;
    queue_info.pQueuePriorities = &priority;

    VkDeviceCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
    info.queueCreateInfoCount = 1;
    info.pQueueCreateInfos = &queue_info;
    info.enabledExtensionCount = static_cast<uint32_t>(extensions.size());
    info.ppEnabledExtensionNames = extensions.data();
    if (vkCreateDevice(physical_device_, &info, nullptr, &device_) != VK_SUCCESS)
        throw std::runtime_error("vkCreateDevice failed");
    vkGetDeviceQueue(device_, queue_family_, 0, &queue_);
}

void VulkanContext::create_descriptor_pool()
{
    // Sized for the font atlas plus our piece textures (a handful of textures).
    VkDescriptorPoolSize pool_sizes[] = {
        {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 64},
        {VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, IMGUI_IMPL_VULKAN_MINIMUM_SAMPLED_IMAGE_POOL_SIZE + 64},
        {VK_DESCRIPTOR_TYPE_SAMPLER, IMGUI_IMPL_VULKAN_MINIMUM_SAMPLER_POOL_SIZE + 64},
    };
    VkDescriptorPoolCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    info.flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT;
    info.maxSets = 0;
    for (const auto& s : pool_sizes)
        info.maxSets += s.descriptorCount;
    info.poolSizeCount = static_cast<uint32_t>(std::size(pool_sizes));
    info.pPoolSizes = pool_sizes;
    check_vk_result(vkCreateDescriptorPool(device_, &info, nullptr, &descriptor_pool_));
}

void VulkanContext::create_window(SDL_Window* window)
{
    if (!SDL_Vulkan_CreateSurface(window, instance_, nullptr, &surface_))
        throw std::runtime_error(std::string("SDL_Vulkan_CreateSurface failed: ") + SDL_GetError());

    VkBool32 supported = VK_FALSE;
    vkGetPhysicalDeviceSurfaceSupportKHR(physical_device_, queue_family_, surface_, &supported);
    if (supported != VK_TRUE)
        throw std::runtime_error("selected GPU cannot present to the window surface");

    ImGui_ImplVulkanH_Window* wd = &window_data_;
    wd->Surface = surface_;
    const VkFormat formats[] = {VK_FORMAT_B8G8R8A8_UNORM, VK_FORMAT_R8G8B8A8_UNORM, VK_FORMAT_B8G8R8_UNORM,
                                VK_FORMAT_R8G8B8_UNORM};
    wd->SurfaceFormat = ImGui_ImplVulkanH_SelectSurfaceFormat(physical_device_, surface_, formats, std::size(formats),
                                                              VK_COLORSPACE_SRGB_NONLINEAR_KHR);
    const VkPresentModeKHR present_modes[] = {VK_PRESENT_MODE_FIFO_KHR};
    wd->PresentMode = ImGui_ImplVulkanH_SelectPresentMode(physical_device_, surface_, present_modes,
                                                          static_cast<int>(std::size(present_modes)));

    int w = 0;
    int h = 0;
    SDL_GetWindowSizeInPixels(window, &w, &h);
    ImGui_ImplVulkanH_CreateOrResizeWindow(instance_, physical_device_, device_, wd, queue_family_, nullptr, w, h,
                                           min_image_count_, 0);
}

ImGui_ImplVulkan_InitInfo VulkanContext::imgui_init_info() const
{
    ImGui_ImplVulkan_InitInfo info{};
    info.ApiVersion = VK_API_VERSION_1_1;
    info.Instance = instance_;
    info.PhysicalDevice = physical_device_;
    info.Device = device_;
    info.QueueFamily = queue_family_;
    info.Queue = queue_;
    info.DescriptorPool = descriptor_pool_;
    info.MinImageCount = min_image_count_;
    info.ImageCount = window_data_.ImageCount;
    info.PipelineInfoMain.RenderPass = window_data_.RenderPass;
    info.PipelineInfoMain.Subpass = 0;
    info.PipelineInfoMain.MSAASamples = VK_SAMPLE_COUNT_1_BIT;
    info.CheckVkResultFn = check_vk_result;
    return info;
}

void VulkanContext::update_swapchain(SDL_Window* window)
{
    int w = 0;
    int h = 0;
    SDL_GetWindowSizeInPixels(window, &w, &h);
    if (w <= 0 || h <= 0)
        return;
    if (!swapchain_rebuild_ && window_data_.Width == w && window_data_.Height == h)
        return;
    ImGui_ImplVulkan_SetMinImageCount(min_image_count_);
    ImGui_ImplVulkanH_CreateOrResizeWindow(instance_, physical_device_, device_, &window_data_, queue_family_, nullptr,
                                           w, h, min_image_count_, 0);
    window_data_.FrameIndex = 0;
    swapchain_rebuild_ = false;
}

void VulkanContext::render(ImDrawData* draw_data, const ImVec4& clear)
{
    const bool minimized = draw_data->DisplaySize.x <= 0.0f || draw_data->DisplaySize.y <= 0.0f;
    if (minimized)
        return;
    window_data_.ClearValue.color.float32[0] = clear.x * clear.w;
    window_data_.ClearValue.color.float32[1] = clear.y * clear.w;
    window_data_.ClearValue.color.float32[2] = clear.z * clear.w;
    window_data_.ClearValue.color.float32[3] = clear.w;
    frame_render(draw_data);
    frame_present();
}

void VulkanContext::frame_render(ImDrawData* draw_data)
{
    ImGui_ImplVulkanH_Window* wd = &window_data_;
    VkSemaphore image_acquired = wd->FrameSemaphores[wd->SemaphoreIndex].ImageAcquiredSemaphore;
    VkSemaphore render_complete = wd->FrameSemaphores[wd->SemaphoreIndex].RenderCompleteSemaphore;
    VkResult err =
        vkAcquireNextImageKHR(device_, wd->Swapchain, UINT64_MAX, image_acquired, VK_NULL_HANDLE, &wd->FrameIndex);
    if (err == VK_ERROR_OUT_OF_DATE_KHR || err == VK_SUBOPTIMAL_KHR)
        swapchain_rebuild_ = true;
    if (err == VK_ERROR_OUT_OF_DATE_KHR)
        return;
    if (err != VK_SUBOPTIMAL_KHR)
        check_vk_result(err);

    ImGui_ImplVulkanH_Frame* fd = &wd->Frames[wd->FrameIndex];
    check_vk_result(vkWaitForFences(device_, 1, &fd->Fence, VK_TRUE, UINT64_MAX));
    check_vk_result(vkResetFences(device_, 1, &fd->Fence));
    check_vk_result(vkResetCommandPool(device_, fd->CommandPool, 0));

    VkCommandBufferBeginInfo begin{};
    begin.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    begin.flags |= VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    check_vk_result(vkBeginCommandBuffer(fd->CommandBuffer, &begin));

    VkRenderPassBeginInfo rp{};
    rp.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
    rp.renderPass = wd->RenderPass;
    rp.framebuffer = fd->Framebuffer;
    rp.renderArea.extent.width = static_cast<uint32_t>(wd->Width);
    rp.renderArea.extent.height = static_cast<uint32_t>(wd->Height);
    rp.clearValueCount = 1;
    rp.pClearValues = &wd->ClearValue;
    vkCmdBeginRenderPass(fd->CommandBuffer, &rp, VK_SUBPASS_CONTENTS_INLINE);

    ImGui_ImplVulkan_RenderDrawData(draw_data, fd->CommandBuffer);

    vkCmdEndRenderPass(fd->CommandBuffer);
    check_vk_result(vkEndCommandBuffer(fd->CommandBuffer));

    VkPipelineStageFlags wait_stage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    VkSubmitInfo submit{};
    submit.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    submit.waitSemaphoreCount = 1;
    submit.pWaitSemaphores = &image_acquired;
    submit.pWaitDstStageMask = &wait_stage;
    submit.commandBufferCount = 1;
    submit.pCommandBuffers = &fd->CommandBuffer;
    submit.signalSemaphoreCount = 1;
    submit.pSignalSemaphores = &render_complete;
    check_vk_result(vkQueueSubmit(queue_, 1, &submit, fd->Fence));
}

void VulkanContext::frame_present()
{
    if (swapchain_rebuild_)
        return;
    ImGui_ImplVulkanH_Window* wd = &window_data_;
    VkSemaphore render_complete = wd->FrameSemaphores[wd->SemaphoreIndex].RenderCompleteSemaphore;
    VkPresentInfoKHR info{};
    info.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
    info.waitSemaphoreCount = 1;
    info.pWaitSemaphores = &render_complete;
    info.swapchainCount = 1;
    info.pSwapchains = &wd->Swapchain;
    info.pImageIndices = &wd->FrameIndex;
    VkResult err = vkQueuePresentKHR(queue_, &info);
    if (err == VK_ERROR_OUT_OF_DATE_KHR || err == VK_SUBOPTIMAL_KHR)
        swapchain_rebuild_ = true;
    if (err == VK_ERROR_OUT_OF_DATE_KHR)
        return;
    if (err != VK_SUBOPTIMAL_KHR)
        check_vk_result(err);
    wd->SemaphoreIndex = (wd->SemaphoreIndex + 1) % wd->SemaphoreCount;
}

void VulkanContext::wait_idle() const
{
    if (device_ != VK_NULL_HANDLE)
        check_vk_result(vkDeviceWaitIdle(device_));
}

void VulkanContext::shutdown()
{
    if (instance_ == VK_NULL_HANDLE)
        return;
    wait_idle();
    if (initialised_)
        ImGui_ImplVulkanH_DestroyWindow(instance_, device_, &window_data_, nullptr);
    // The ImGui helper does not own the (user provided) surface.
    if (surface_ != VK_NULL_HANDLE)
        vkDestroySurfaceKHR(instance_, surface_, nullptr);
    if (descriptor_pool_ != VK_NULL_HANDLE)
        vkDestroyDescriptorPool(device_, descriptor_pool_, nullptr);
    if (device_ != VK_NULL_HANDLE)
        vkDestroyDevice(device_, nullptr);
    if (debug_messenger_ != VK_NULL_HANDLE)
    {
        auto destroy = reinterpret_cast<PFN_vkDestroyDebugUtilsMessengerEXT>(
            vkGetInstanceProcAddr(instance_, "vkDestroyDebugUtilsMessengerEXT"));
        if (destroy)
            destroy(instance_, debug_messenger_, nullptr);
    }
    vkDestroyInstance(instance_, nullptr);
    instance_ = VK_NULL_HANDLE;
    device_ = VK_NULL_HANDLE;
    descriptor_pool_ = VK_NULL_HANDLE;
    surface_ = VK_NULL_HANDLE;
    initialised_ = false;
}

} // namespace ui
