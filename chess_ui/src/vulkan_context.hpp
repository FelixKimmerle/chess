#pragma once

#include <imgui.h>
#include <imgui_impl_vulkan.h>
#include <vulkan/vulkan.h>

struct SDL_Window;

namespace ui
{

// Owns the Vulkan instance, device and swapchain for one SDL window and
// renders Dear ImGui draw data into it. Adapted from Dear ImGui's
// example_sdl3_vulkan (uses the ImGui_ImplVulkanH window helpers).
class VulkanContext
{
  public:
    VulkanContext() = default;
    VulkanContext(const VulkanContext&) = delete;
    VulkanContext& operator=(const VulkanContext&) = delete;
    ~VulkanContext();

    // Creates instance, device and swapchain. `validation` enables the Khronos
    // validation layer when it is installed.
    bool init(SDL_Window* window, bool validation);
    void shutdown();

    // Fills the info needed by ImGui_ImplVulkan_Init.
    [[nodiscard]] ImGui_ImplVulkan_InitInfo imgui_init_info() const;

    // Recreates the swapchain after a resize / out of date error.
    void update_swapchain(SDL_Window* window);

    // Records, submits and presents one frame.
    void render(ImDrawData* draw_data, const ImVec4& clear_color);

    void wait_idle() const;

  private:
    void create_instance(SDL_Window* window, bool validation);
    void select_device();
    void create_device();
    void create_descriptor_pool();
    void create_window(SDL_Window* window);
    void frame_render(ImDrawData* draw_data);
    void frame_present();

    VkInstance instance_ = VK_NULL_HANDLE;
    VkDebugUtilsMessengerEXT debug_messenger_ = VK_NULL_HANDLE;
    VkPhysicalDevice physical_device_ = VK_NULL_HANDLE;
    VkDevice device_ = VK_NULL_HANDLE;
    uint32_t queue_family_ = static_cast<uint32_t>(-1);
    VkQueue queue_ = VK_NULL_HANDLE;
    VkDescriptorPool descriptor_pool_ = VK_NULL_HANDLE;
    VkSurfaceKHR surface_ = VK_NULL_HANDLE;

    ImGui_ImplVulkanH_Window window_data_{};
    uint32_t min_image_count_ = 2;
    bool swapchain_rebuild_ = false;
    bool initialised_ = false;
};

void check_vk_result(VkResult err);

} // namespace ui
