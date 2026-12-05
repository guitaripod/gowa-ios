/* The live draw engine's D3D12 device and swap chain on Apple: vkd3d on
 * MoltenVK. The swap chain keeps its own R8G8B8A8 back buffers (a Metal
 * layer offers no RGBA8 format, and the engine's pipelines and copies are
 * built for it) and at Present blits the current one, aspect-fitted, into the
 * CAMetalLayer's drawable. Without a layer it runs headless: the same back
 * buffers, nothing shown. The DXGI interface IDs are defined here: vkd3d's
 * libraries define the D3D12 ones but not these. */
#if defined(PS3_LD_VKD3D)

#define VK_USE_PLATFORM_METAL_EXT 1
#include <vulkan/vulkan.h>
#include <windows.h>
#include <d3d12.h>
#undef DEFINE_GUID
#define DEFINE_GUID(name, l, w1, w2, b1, b2, b3, b4, b5, b6, b7, b8) \
    const GUID name = { l, w1, w2, { b1, b2, b3, b4, b5, b6, b7, b8 } }
#include <dxgi1_6.h>
#include <vkd3d.h>
#include <pthread.h>

#include "ld_apple_device.h"

#define LD_SC_MAX_BUFFERS 4
#define LD_SC_MAX_IMAGES  8

static struct {
    void*    layer;
    unsigned width, height;
} s_host;

void rsx_live_draw_apple_set_layer(void* metal_layer, unsigned width_px, unsigned height_px)
{
    s_host.layer = metal_layer;
    s_host.width = width_px;
    s_host.height = height_px;
}

BOOL GetClientRect(HWND w, RECT* r)
{
    if (!w || w != s_host.layer || !s_host.width || !r) return FALSE;
    r->left = 0; r->top = 0;
    r->right = (LONG)s_host.width; r->bottom = (LONG)s_host.height;
    return TRUE;
}

static HRESULT ld_apple_signal_event(HANDLE event)
{
    return SetEvent(event) ? S_OK : E_FAIL;
}

/** The Vulkan functions the swap chain calls itself, loaded through MoltenVK's vkGetInstanceProcAddr. */
typedef struct {
    PFN_vkGetDeviceProcAddr                     GetDeviceProcAddr;
    PFN_vkGetPhysicalDeviceMemoryProperties     GetPhysicalDeviceMemoryProperties;
    PFN_vkGetPhysicalDeviceProperties           GetPhysicalDeviceProperties;
    PFN_vkCreateMetalSurfaceEXT                 CreateMetalSurfaceEXT;
    PFN_vkDestroySurfaceKHR                     DestroySurfaceKHR;
    PFN_vkGetPhysicalDeviceSurfaceSupportKHR    GetPhysicalDeviceSurfaceSupportKHR;
    PFN_vkGetPhysicalDeviceSurfaceCapabilitiesKHR GetPhysicalDeviceSurfaceCapabilitiesKHR;
    PFN_vkGetPhysicalDeviceSurfaceFormatsKHR    GetPhysicalDeviceSurfaceFormatsKHR;
    PFN_vkGetPhysicalDeviceSurfacePresentModesKHR GetPhysicalDeviceSurfacePresentModesKHR;
    PFN_vkCreateSwapchainKHR                    CreateSwapchainKHR;
    PFN_vkDestroySwapchainKHR                   DestroySwapchainKHR;
    PFN_vkGetSwapchainImagesKHR                 GetSwapchainImagesKHR;
    PFN_vkAcquireNextImageKHR                   AcquireNextImageKHR;
    PFN_vkQueuePresentKHR                       QueuePresentKHR;
    PFN_vkCreateImage                           CreateImage;
    PFN_vkDestroyImage                          DestroyImage;
    PFN_vkGetImageMemoryRequirements            GetImageMemoryRequirements;
    PFN_vkAllocateMemory                        AllocateMemory;
    PFN_vkFreeMemory                            FreeMemory;
    PFN_vkBindImageMemory                       BindImageMemory;
    PFN_vkCreateCommandPool                     CreateCommandPool;
    PFN_vkDestroyCommandPool                    DestroyCommandPool;
    PFN_vkAllocateCommandBuffers                AllocateCommandBuffers;
    PFN_vkBeginCommandBuffer                    BeginCommandBuffer;
    PFN_vkEndCommandBuffer                      EndCommandBuffer;
    PFN_vkResetCommandBuffer                    ResetCommandBuffer;
    PFN_vkCmdPipelineBarrier                    CmdPipelineBarrier;
    PFN_vkCmdBlitImage                          CmdBlitImage;
    PFN_vkCmdClearColorImage                    CmdClearColorImage;
    PFN_vkCreateSemaphore                       CreateSemaphore;
    PFN_vkDestroySemaphore                      DestroySemaphore;
    PFN_vkCreateFence                           CreateFence;
    PFN_vkDestroyFence                          DestroyFence;
    PFN_vkWaitForFences                         WaitForFences;
    PFN_vkResetFences                           ResetFences;
    PFN_vkQueueSubmit                           QueueSubmit;
    PFN_vkDeviceWaitIdle                        DeviceWaitIdle;
} ld_vk;

typedef struct ld_swapchain {
    IDXGISwapChain3          iface;
    LONG                     refs;
    ID3D12Device*            dev;
    ID3D12CommandQueue*      queue;
    DXGI_SWAP_CHAIN_DESC1    desc;
    int                      vsync;

    ld_vk                    vk;
    VkInstance               vk_instance;
    VkPhysicalDevice         vk_physical;
    VkDevice                 vk_device;
    uint32_t                 vk_family;

    ID3D12Resource*          buffers[LD_SC_MAX_BUFFERS];
    VkImage                  buffer_images[LD_SC_MAX_BUFFERS];
    VkDeviceMemory           buffer_memory[LD_SC_MAX_BUFFERS];
    UINT                     current;

    ID3D12Fence*             fence;
    UINT64                   fence_value;
    HANDLE                   fence_event;

    VkSurfaceKHR             surface;
    VkSwapchainKHR           swapchain;
    VkFormat                 swap_format;
    VkExtent2D               swap_extent;
    uint32_t                 image_count;
    VkImage                  images[LD_SC_MAX_IMAGES];
    VkSemaphore              rendered[LD_SC_MAX_IMAGES];
    VkCommandPool            pool;
    VkCommandBuffer          cmd[LD_SC_MAX_BUFFERS];
    VkFence                  done[LD_SC_MAX_BUFFERS];
    VkSemaphore              acquired[LD_SC_MAX_BUFFERS];
    unsigned long long       presents;
} ld_swapchain;

static ld_swapchain* sc_of(IDXGISwapChain3* i) { return (ld_swapchain*)i; }

static HRESULT STDMETHODCALLTYPE sc_QueryInterface(IDXGISwapChain3* i, REFIID iid, void** out)
{
    if (IsEqualGUID(iid, &IID_IUnknown) || IsEqualGUID(iid, &IID_IDXGIObject) ||
        IsEqualGUID(iid, &IID_IDXGIDeviceSubObject) || IsEqualGUID(iid, &IID_IDXGISwapChain) ||
        IsEqualGUID(iid, &IID_IDXGISwapChain1) || IsEqualGUID(iid, &IID_IDXGISwapChain2) ||
        IsEqualGUID(iid, &IID_IDXGISwapChain3)) {
        i->lpVtbl->AddRef(i);
        *out = i;
        return S_OK;
    }
    *out = NULL;
    return E_NOINTERFACE;
}

static ULONG STDMETHODCALLTYPE sc_AddRef(IDXGISwapChain3* i) { return (ULONG)InterlockedIncrement(&sc_of(i)->refs); }

static void sc_destroy(ld_swapchain* sc);

static ULONG STDMETHODCALLTYPE sc_Release(IDXGISwapChain3* i)
{
    const LONG r = InterlockedDecrement(&sc_of(i)->refs);
    if (!r) sc_destroy(sc_of(i));
    return (ULONG)r;
}

static HRESULT STDMETHODCALLTYPE sc_unsupported(void) { return DXGI_ERROR_INVALID_CALL; }

static HRESULT STDMETHODCALLTYPE sc_GetDevice(IDXGISwapChain3* i, REFIID iid, void** out)
{
    return sc_of(i)->dev->lpVtbl->QueryInterface(sc_of(i)->dev, iid, out);
}

static HRESULT STDMETHODCALLTYPE sc_GetBuffer(IDXGISwapChain3* i, UINT index, REFIID iid, void** out)
{
    ld_swapchain* sc = sc_of(i);
    if (index >= sc->desc.BufferCount || !sc->buffers[index]) return DXGI_ERROR_INVALID_CALL;
    return sc->buffers[index]->lpVtbl->QueryInterface(sc->buffers[index], iid, out);
}

static HRESULT STDMETHODCALLTYPE sc_GetDesc1(IDXGISwapChain3* i, DXGI_SWAP_CHAIN_DESC1* d)
{
    *d = sc_of(i)->desc;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE sc_GetFrameStatistics(IDXGISwapChain3* i, DXGI_FRAME_STATISTICS* st)
{
    (void)i; (void)st;
    return DXGI_ERROR_INVALID_CALL;
}

static HRESULT STDMETHODCALLTYPE sc_GetLastPresentCount(IDXGISwapChain3* i, UINT* n)
{
    *n = (UINT)sc_of(i)->presents;
    return S_OK;
}

static UINT STDMETHODCALLTYPE sc_GetCurrentBackBufferIndex(IDXGISwapChain3* i) { return sc_of(i)->current; }

/** Waits until the D3D12 queue has run everything submitted so far. */
static void sc_queue_drain(ld_swapchain* sc)
{
    const UINT64 v = ++sc->fence_value;
    if (FAILED(sc->queue->lpVtbl->Signal(sc->queue, sc->fence, v))) return;
    if (sc->fence->lpVtbl->GetCompletedValue(sc->fence) >= v) return;
    if (SUCCEEDED(sc->fence->lpVtbl->SetEventOnCompletion(sc->fence, v, sc->fence_event)))
        WaitForSingleObject(sc->fence_event, INFINITE);
}

/** Headless: keeps at most BufferCount frames in flight, as a flip-model swap chain would. */
static void sc_headless_throttle(ld_swapchain* sc)
{
    const UINT64 v = ++sc->fence_value;
    if (FAILED(sc->queue->lpVtbl->Signal(sc->queue, sc->fence, v))) return;
    const UINT64 keep = sc->desc.BufferCount > 1 ? sc->desc.BufferCount - 1 : 1;
    if (v <= keep) return;
    const UINT64 need = v - keep;
    if (sc->fence->lpVtbl->GetCompletedValue(sc->fence) >= need) return;
    if (SUCCEEDED(sc->fence->lpVtbl->SetEventOnCompletion(sc->fence, need, sc->fence_event)))
        WaitForSingleObject(sc->fence_event, INFINITE);
}

static int sc_make_swapchain(ld_swapchain* sc);
static void sc_free_swapchain(ld_swapchain* sc);

/** The back buffer's rectangle inside the drawable, keeping its aspect (black bars on the rest). */
static void sc_fit(const ld_swapchain* sc, VkOffset3D* o0, VkOffset3D* o1)
{
    const double sw = sc->desc.Width, sh = sc->desc.Height;
    const double dw = sc->swap_extent.width, dh = sc->swap_extent.height;
    double w = dw, h = dw * sh / sw;
    if (h > dh) { h = dh; w = dh * sw / sh; }
    const int x0 = (int)((dw - w) * 0.5 + 0.5), y0 = (int)((dh - h) * 0.5 + 0.5);
    o0->x = x0; o0->y = y0; o0->z = 0;
    o1->x = x0 + (int)(w + 0.5); o1->y = y0 + (int)(h + 0.5); o1->z = 1;
    if (o1->x > (int)dw) o1->x = (int)dw;
    if (o1->y > (int)dh) o1->y = (int)dh;
}

static void sc_record_blit(ld_swapchain* sc, VkCommandBuffer cb, VkImage src, VkImage dst)
{
    const ld_vk* vk = &sc->vk;
    const VkImageSubresourceRange range = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
    VkImageMemoryBarrier b[2];
    memset(b, 0, sizeof b);
    b[0].sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    b[0].srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_TRANSFER_WRITE_BIT | VK_ACCESS_SHADER_WRITE_BIT;
    b[0].dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
    b[0].oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    b[0].newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    b[0].srcQueueFamilyIndex = b[0].dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b[0].image = src; b[0].subresourceRange = range;
    b[1] = b[0];
    b[1].srcAccessMask = 0;
    b[1].dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    b[1].oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    b[1].newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    b[1].image = dst;
    vk->CmdPipelineBarrier(cb, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0, NULL, 2, b);
    const VkClearColorValue black = { { 0.0f, 0.0f, 0.0f, 1.0f } };
    vk->CmdClearColorImage(cb, dst, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &black, 1, &range);
    VkMemoryBarrier mb = { VK_STRUCTURE_TYPE_MEMORY_BARRIER, NULL, VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_TRANSFER_WRITE_BIT };
    vk->CmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 1, &mb, 0, NULL, 0, NULL);
    VkImageBlit region;
    memset(&region, 0, sizeof region);
    region.srcSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    region.srcSubresource.layerCount = 1;
    region.srcOffsets[1].x = (int32_t)sc->desc.Width;
    region.srcOffsets[1].y = (int32_t)sc->desc.Height;
    region.srcOffsets[1].z = 1;
    region.dstSubresource = region.srcSubresource;
    sc_fit(sc, &region.dstOffsets[0], &region.dstOffsets[1]);
    vk->CmdBlitImage(cb, src, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, dst, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region,
                     VK_FILTER_LINEAR);
    b[1].srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    b[1].dstAccessMask = 0;
    b[1].oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    b[1].newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
    vk->CmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, 0, 0, NULL, 0, NULL, 1, &b[1]);
}

/** Shows back buffer `current` in the layer's next drawable. A lost or resized drawable makes a new Vulkan swap chain. */
static HRESULT sc_present_to_layer(ld_swapchain* sc)
{
    const ld_vk* vk = &sc->vk;
    const UINT slot = sc->current;
    if (!sc->swapchain && !sc_make_swapchain(sc)) return S_OK;
    vk->WaitForFences(sc->vk_device, 1, &sc->done[slot], VK_TRUE, UINT64_MAX);
    uint32_t index = 0;
    VkResult r = vk->AcquireNextImageKHR(sc->vk_device, sc->swapchain, UINT64_MAX, sc->acquired[slot], VK_NULL_HANDLE, &index);
    if (r == VK_ERROR_OUT_OF_DATE_KHR) {
        sc_queue_drain(sc);
        sc_free_swapchain(sc);
        return S_OK;
    }
    if (r != VK_SUCCESS && r != VK_SUBOPTIMAL_KHR) return DXGI_ERROR_DEVICE_REMOVED;
    vk->ResetFences(sc->vk_device, 1, &sc->done[slot]);
    VkCommandBuffer cb = sc->cmd[slot];
    vk->ResetCommandBuffer(cb, 0);
    const VkCommandBufferBeginInfo bi = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, NULL,
                                          VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT, NULL };
    vk->BeginCommandBuffer(cb, &bi);
    sc_record_blit(sc, cb, sc->buffer_images[slot], sc->images[index]);
    vk->EndCommandBuffer(cb);
    const VkPipelineStageFlags wait_stage = VK_PIPELINE_STAGE_TRANSFER_BIT;
    VkSubmitInfo si;
    memset(&si, 0, sizeof si);
    si.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    si.waitSemaphoreCount = 1; si.pWaitSemaphores = &sc->acquired[slot]; si.pWaitDstStageMask = &wait_stage;
    si.commandBufferCount = 1; si.pCommandBuffers = &cb;
    si.signalSemaphoreCount = 1; si.pSignalSemaphores = &sc->rendered[index];
    VkPresentInfoKHR pi;
    memset(&pi, 0, sizeof pi);
    pi.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
    pi.waitSemaphoreCount = 1; pi.pWaitSemaphores = &sc->rendered[index];
    pi.swapchainCount = 1; pi.pSwapchains = &sc->swapchain; pi.pImageIndices = &index;
    VkQueue q = vkd3d_acquire_vk_queue(sc->queue);
    r = vk->QueueSubmit(q, 1, &si, sc->done[slot]);
    const VkResult pr = r == VK_SUCCESS ? vk->QueuePresentKHR(q, &pi) : r;
    vkd3d_release_vk_queue(sc->queue);
    if (r != VK_SUCCESS) return DXGI_ERROR_DEVICE_REMOVED;
    if (pr == VK_ERROR_OUT_OF_DATE_KHR || pr == VK_SUBOPTIMAL_KHR) {
        sc_queue_drain(sc);
        sc_free_swapchain(sc);
    }
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE sc_Present(IDXGISwapChain3* i, UINT sync, UINT flags)
{
    (void)sync; (void)flags;
    ld_swapchain* sc = sc_of(i);
    HRESULT hr = S_OK;
    if (sc->surface) hr = sc_present_to_layer(sc);
    else sc_headless_throttle(sc);
    sc->presents++;
    sc->current = (sc->current + 1u) % sc->desc.BufferCount;
    return hr;
}

static HRESULT STDMETHODCALLTYPE sc_Present1(IDXGISwapChain3* i, UINT sync, UINT flags, const DXGI_PRESENT_PARAMETERS* p)
{
    (void)p;
    return sc_Present(i, sync, flags);
}

static HRESULT STDMETHODCALLTYPE sc_SetMaximumFrameLatency(IDXGISwapChain3* i, UINT n) { (void)i; (void)n; return S_OK; }
static HRESULT STDMETHODCALLTYPE sc_GetMaximumFrameLatency(IDXGISwapChain3* i, UINT* n) { *n = sc_of(i)->desc.BufferCount; return S_OK; }

static IDXGISwapChain3Vtbl s_sc_vtbl;

/** Fills the vtable once: the calls the engine makes do their work, every other one answers DXGI_ERROR_INVALID_CALL. */
static void sc_vtbl_init(void)
{
    void** slots = (void**)&s_sc_vtbl;
    for (size_t k = 0; k < sizeof s_sc_vtbl / sizeof(void*); k++) slots[k] = (void*)sc_unsupported;
    s_sc_vtbl.QueryInterface = sc_QueryInterface;
    s_sc_vtbl.AddRef = sc_AddRef;
    s_sc_vtbl.Release = sc_Release;
    s_sc_vtbl.GetDevice = sc_GetDevice;
    s_sc_vtbl.Present = sc_Present;
    s_sc_vtbl.Present1 = sc_Present1;
    s_sc_vtbl.GetBuffer = sc_GetBuffer;
    s_sc_vtbl.GetDesc1 = sc_GetDesc1;
    s_sc_vtbl.GetFrameStatistics = sc_GetFrameStatistics;
    s_sc_vtbl.GetLastPresentCount = sc_GetLastPresentCount;
    s_sc_vtbl.GetCurrentBackBufferIndex = sc_GetCurrentBackBufferIndex;
    s_sc_vtbl.SetMaximumFrameLatency = sc_SetMaximumFrameLatency;
    s_sc_vtbl.GetMaximumFrameLatency = sc_GetMaximumFrameLatency;
}

static int sc_load_vk(ld_swapchain* sc)
{
    ld_vk* vk = &sc->vk;
    sc->vk_instance = vkd3d_instance_get_vk_instance(vkd3d_instance_from_device(sc->dev));
    sc->vk_physical = vkd3d_get_vk_physical_device(sc->dev);
    sc->vk_device = vkd3d_get_vk_device(sc->dev);
    sc->vk_family = vkd3d_get_vk_queue_family_index(sc->queue);
#define LD_VKI(name) (vk->name = (PFN_vk##name)vkGetInstanceProcAddr(sc->vk_instance, "vk" #name))
#define LD_VKD(name) (vk->name = (PFN_vk##name)vk->GetDeviceProcAddr(sc->vk_device, "vk" #name))
    LD_VKI(GetDeviceProcAddr); LD_VKI(GetPhysicalDeviceMemoryProperties); LD_VKI(GetPhysicalDeviceProperties);
    LD_VKI(CreateMetalSurfaceEXT); LD_VKI(DestroySurfaceKHR); LD_VKI(GetPhysicalDeviceSurfaceSupportKHR);
    LD_VKI(GetPhysicalDeviceSurfaceCapabilitiesKHR); LD_VKI(GetPhysicalDeviceSurfaceFormatsKHR);
    LD_VKI(GetPhysicalDeviceSurfacePresentModesKHR);
    if (!vk->GetDeviceProcAddr) return 0;
    LD_VKD(CreateSwapchainKHR); LD_VKD(DestroySwapchainKHR); LD_VKD(GetSwapchainImagesKHR); LD_VKD(AcquireNextImageKHR);
    LD_VKD(QueuePresentKHR); LD_VKD(CreateImage); LD_VKD(DestroyImage); LD_VKD(GetImageMemoryRequirements);
    LD_VKD(AllocateMemory); LD_VKD(FreeMemory); LD_VKD(BindImageMemory); LD_VKD(CreateCommandPool);
    LD_VKD(DestroyCommandPool); LD_VKD(AllocateCommandBuffers); LD_VKD(BeginCommandBuffer); LD_VKD(EndCommandBuffer);
    LD_VKD(ResetCommandBuffer); LD_VKD(CmdPipelineBarrier); LD_VKD(CmdBlitImage); LD_VKD(CmdClearColorImage);
    LD_VKD(CreateSemaphore); LD_VKD(DestroySemaphore); LD_VKD(CreateFence); LD_VKD(DestroyFence); LD_VKD(WaitForFences);
    LD_VKD(ResetFences); LD_VKD(QueueSubmit); LD_VKD(DeviceWaitIdle);
#undef LD_VKI
#undef LD_VKD
    return vk->CreateImage && vk->QueueSubmit && vk->CmdBlitImage;
}

/** One back buffer: a Vulkan image of our own, wrapped as a D3D12 resource whose PRESENT state is COPY_SOURCE. */
static int sc_make_buffer(ld_swapchain* sc, UINT i)
{
    const ld_vk* vk = &sc->vk;
    VkImageCreateInfo ii;
    memset(&ii, 0, sizeof ii);
    ii.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    ii.imageType = VK_IMAGE_TYPE_2D;
    ii.format = VK_FORMAT_R8G8B8A8_UNORM;
    ii.extent.width = sc->desc.Width; ii.extent.height = sc->desc.Height; ii.extent.depth = 1;
    ii.mipLevels = 1; ii.arrayLayers = 1; ii.samples = VK_SAMPLE_COUNT_1_BIT;
    ii.tiling = VK_IMAGE_TILING_OPTIMAL;
    ii.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT |
               VK_IMAGE_USAGE_SAMPLED_BIT;
    ii.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    ii.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    if (vk->CreateImage(sc->vk_device, &ii, NULL, &sc->buffer_images[i]) != VK_SUCCESS) return 0;
    VkMemoryRequirements req;
    vk->GetImageMemoryRequirements(sc->vk_device, sc->buffer_images[i], &req);
    VkPhysicalDeviceMemoryProperties mp;
    vk->GetPhysicalDeviceMemoryProperties(sc->vk_physical, &mp);
    uint32_t type = UINT32_MAX;
    for (uint32_t t = 0; t < mp.memoryTypeCount && type == UINT32_MAX; t++)
        if ((req.memoryTypeBits & (1u << t)) && (mp.memoryTypes[t].propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT))
            type = t;
    if (type == UINT32_MAX) return 0;
    const VkMemoryAllocateInfo ai = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, NULL, req.size, type };
    if (vk->AllocateMemory(sc->vk_device, &ai, NULL, &sc->buffer_memory[i]) != VK_SUCCESS) return 0;
    if (vk->BindImageMemory(sc->vk_device, sc->buffer_images[i], sc->buffer_memory[i], 0) != VK_SUCCESS) return 0;
    struct vkd3d_image_resource_create_info ri;
    memset(&ri, 0, sizeof ri);
    ri.type = VKD3D_STRUCTURE_TYPE_IMAGE_RESOURCE_CREATE_INFO;
    ri.vk_image = sc->buffer_images[i];
    ri.desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    ri.desc.Width = sc->desc.Width; ri.desc.Height = sc->desc.Height;
    ri.desc.DepthOrArraySize = 1; ri.desc.MipLevels = 1;
    ri.desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    ri.desc.SampleDesc.Count = 1;
    ri.desc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
    ri.desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    ri.flags = VKD3D_RESOURCE_INITIAL_STATE_TRANSITION | VKD3D_RESOURCE_PRESENT_STATE_TRANSITION;
    ri.present_state = D3D12_RESOURCE_STATE_COPY_SOURCE;
    if (FAILED(vkd3d_create_image_resource(sc->dev, &ri, &sc->buffers[i]))) return 0;
    sc->buffers[i]->lpVtbl->SetName(sc->buffers[i], L"ld-apple-backbuffer");
    return 1;
}

/** The Vulkan swap chain on the layer's surface, at the size the surface reports (the layer's drawable). */
static int sc_make_swapchain(ld_swapchain* sc)
{
    const ld_vk* vk = &sc->vk;
    VkSurfaceCapabilitiesKHR caps;
    if (vk->GetPhysicalDeviceSurfaceCapabilitiesKHR(sc->vk_physical, sc->surface, &caps) != VK_SUCCESS) return 0;
    VkExtent2D ext = caps.currentExtent;
    if (ext.width == UINT32_MAX || !ext.width || !ext.height) {
        ext.width = s_host.width ? s_host.width : sc->desc.Width;
        ext.height = s_host.height ? s_host.height : sc->desc.Height;
    }
    if (ext.width < caps.minImageExtent.width) ext.width = caps.minImageExtent.width;
    if (ext.height < caps.minImageExtent.height) ext.height = caps.minImageExtent.height;
    if (caps.maxImageExtent.width && ext.width > caps.maxImageExtent.width) ext.width = caps.maxImageExtent.width;
    if (caps.maxImageExtent.height && ext.height > caps.maxImageExtent.height) ext.height = caps.maxImageExtent.height;
    VkSurfaceFormatKHR formats[32];
    uint32_t nf = 32;
    if (vk->GetPhysicalDeviceSurfaceFormatsKHR(sc->vk_physical, sc->surface, &nf, formats) < 0 || !nf) return 0;
    VkSurfaceFormatKHR fmt = formats[0];
    for (uint32_t k = 0; k < nf; k++)
        if (formats[k].format == VK_FORMAT_B8G8R8A8_UNORM) { fmt = formats[k]; break; }
    VkPresentModeKHR modes[8];
    uint32_t nm = 8;
    VkPresentModeKHR mode = VK_PRESENT_MODE_FIFO_KHR;
    if (!sc->vsync && vk->GetPhysicalDeviceSurfacePresentModesKHR(sc->vk_physical, sc->surface, &nm, modes) >= 0)
        for (uint32_t k = 0; k < nm; k++)
            if (modes[k] == VK_PRESENT_MODE_IMMEDIATE_KHR || modes[k] == VK_PRESENT_MODE_MAILBOX_KHR) { mode = modes[k]; break; }
    uint32_t count = caps.minImageCount < 3 ? 3 : caps.minImageCount;
    if (caps.maxImageCount && count > caps.maxImageCount) count = caps.maxImageCount;
    VkSwapchainCreateInfoKHR ci;
    memset(&ci, 0, sizeof ci);
    ci.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
    ci.surface = sc->surface;
    ci.minImageCount = count;
    ci.imageFormat = fmt.format;
    ci.imageColorSpace = fmt.colorSpace;
    ci.imageExtent = ext;
    ci.imageArrayLayers = 1;
    ci.imageUsage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    ci.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    ci.preTransform = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR;
    ci.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    ci.presentMode = mode;
    ci.clipped = VK_TRUE;
    if (vk->CreateSwapchainKHR(sc->vk_device, &ci, NULL, &sc->swapchain) != VK_SUCCESS) { sc->swapchain = VK_NULL_HANDLE; return 0; }
    uint32_t n = LD_SC_MAX_IMAGES;
    if (vk->GetSwapchainImagesKHR(sc->vk_device, sc->swapchain, &n, sc->images) < 0 || !n) { sc_free_swapchain(sc); return 0; }
    sc->image_count = n;
    const VkSemaphoreCreateInfo si = { VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO, NULL, 0 };
    for (uint32_t k = 0; k < n; k++)
        if (vk->CreateSemaphore(sc->vk_device, &si, NULL, &sc->rendered[k]) != VK_SUCCESS) { sc_free_swapchain(sc); return 0; }
    sc->swap_format = fmt.format;
    sc->swap_extent = ext;
    fprintf(stderr, "[apple] swap chain %ux%u (%u images, %s) showing %ux%u frames\n", ext.width, ext.height, n,
            mode == VK_PRESENT_MODE_FIFO_KHR ? "vsync" : "no vsync", sc->desc.Width, sc->desc.Height);
    return 1;
}

static void sc_free_swapchain(ld_swapchain* sc)
{
    const ld_vk* vk = &sc->vk;
    for (uint32_t k = 0; k < sc->image_count; k++)
        if (sc->rendered[k]) { vk->DestroySemaphore(sc->vk_device, sc->rendered[k], NULL); sc->rendered[k] = VK_NULL_HANDLE; }
    sc->image_count = 0;
    if (sc->swapchain) vk->DestroySwapchainKHR(sc->vk_device, sc->swapchain, NULL);
    sc->swapchain = VK_NULL_HANDLE;
}

static int sc_make_present_objects(ld_swapchain* sc)
{
    const ld_vk* vk = &sc->vk;
    const VkMetalSurfaceCreateInfoEXT mi = { VK_STRUCTURE_TYPE_METAL_SURFACE_CREATE_INFO_EXT, NULL, 0, s_host.layer };
    if (!vk->CreateMetalSurfaceEXT || vk->CreateMetalSurfaceEXT(sc->vk_instance, &mi, NULL, &sc->surface) != VK_SUCCESS) {
        sc->surface = VK_NULL_HANDLE;
        return 0;
    }
    VkBool32 ok = VK_FALSE;
    vk->GetPhysicalDeviceSurfaceSupportKHR(sc->vk_physical, sc->vk_family, sc->surface, &ok);
    if (!ok) return 0;
    const VkCommandPoolCreateInfo pi = { VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, NULL,
                                         VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT, sc->vk_family };
    if (vk->CreateCommandPool(sc->vk_device, &pi, NULL, &sc->pool) != VK_SUCCESS) return 0;
    const VkCommandBufferAllocateInfo ai = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, NULL, sc->pool,
                                             VK_COMMAND_BUFFER_LEVEL_PRIMARY, sc->desc.BufferCount };
    if (vk->AllocateCommandBuffers(sc->vk_device, &ai, sc->cmd) != VK_SUCCESS) return 0;
    const VkFenceCreateInfo fi = { VK_STRUCTURE_TYPE_FENCE_CREATE_INFO, NULL, VK_FENCE_CREATE_SIGNALED_BIT };
    const VkSemaphoreCreateInfo si = { VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO, NULL, 0 };
    for (UINT i = 0; i < sc->desc.BufferCount; i++)
        if (vk->CreateFence(sc->vk_device, &fi, NULL, &sc->done[i]) != VK_SUCCESS ||
            vk->CreateSemaphore(sc->vk_device, &si, NULL, &sc->acquired[i]) != VK_SUCCESS)
            return 0;
    return sc_make_swapchain(sc);
}

static void sc_destroy(ld_swapchain* sc)
{
    const ld_vk* vk = &sc->vk;
    if (sc->fence) sc_queue_drain(sc);
    if (sc->vk_device && vk->DeviceWaitIdle) vk->DeviceWaitIdle(sc->vk_device);
    if (sc->vk_device) {
        sc_free_swapchain(sc);
        for (UINT i = 0; i < LD_SC_MAX_BUFFERS; i++) {
            if (sc->done[i]) vk->DestroyFence(sc->vk_device, sc->done[i], NULL);
            if (sc->acquired[i]) vk->DestroySemaphore(sc->vk_device, sc->acquired[i], NULL);
        }
        if (sc->pool) vk->DestroyCommandPool(sc->vk_device, sc->pool, NULL);
        if (sc->surface) vk->DestroySurfaceKHR(sc->vk_instance, sc->surface, NULL);
    }
    for (UINT i = 0; i < LD_SC_MAX_BUFFERS; i++) {
        if (sc->buffers[i]) sc->buffers[i]->lpVtbl->Release(sc->buffers[i]);
        if (sc->buffer_images[i]) vk->DestroyImage(sc->vk_device, sc->buffer_images[i], NULL);
        if (sc->buffer_memory[i]) vk->FreeMemory(sc->vk_device, sc->buffer_memory[i], NULL);
    }
    if (sc->fence) sc->fence->lpVtbl->Release(sc->fence);
    if (sc->fence_event) CloseHandle(sc->fence_event);
    if (sc->queue) sc->queue->lpVtbl->Release(sc->queue);
    if (sc->dev) sc->dev->lpVtbl->Release(sc->dev);
    free(sc);
}

int ld_apple_swapchain_create(ID3D12Device* dev, ID3D12CommandQueue* queue, const DXGI_SWAP_CHAIN_DESC1* desc,
                              int vsync, IDXGISwapChain3** out)
{
    static pthread_once_t once = PTHREAD_ONCE_INIT;
    pthread_once(&once, sc_vtbl_init);
    *out = NULL;
    if (!desc->BufferCount || desc->BufferCount > LD_SC_MAX_BUFFERS || desc->Format != DXGI_FORMAT_R8G8B8A8_UNORM) return 0;
    ld_swapchain* sc = (ld_swapchain*)calloc(1, sizeof *sc);
    if (!sc) return 0;
    sc->iface.lpVtbl = &s_sc_vtbl;
    sc->refs = 1;
    sc->dev = dev; dev->lpVtbl->AddRef(dev);
    sc->queue = queue; queue->lpVtbl->AddRef(queue);
    sc->desc = *desc;
    sc->vsync = vsync;
    sc->fence_event = CreateEventA(NULL, FALSE, FALSE, NULL);
    int ok = sc->fence_event && sc_load_vk(sc) &&
             SUCCEEDED(dev->lpVtbl->CreateFence(dev, 0, D3D12_FENCE_FLAG_NONE, &IID_ID3D12Fence, (void**)&sc->fence));
    for (UINT i = 0; ok && i < desc->BufferCount; i++) ok = sc_make_buffer(sc, i);
    if (ok && s_host.layer && !sc_make_present_objects(sc)) {
        fprintf(stderr, "[apple] the Metal layer cannot be presented to\n");
        ok = 0;
    }
    if (!ok) { sc_destroy(sc); return 0; }
    if (!s_host.layer) fprintf(stderr, "[apple] headless swap chain %ux%u (no Metal layer)\n", desc->Width, desc->Height);
    *out = &sc->iface;
    return 1;
}

int ld_apple_device_create(ID3D12Device** dev, unsigned long long* vram_mb, unsigned* vendor, wchar_t* name, size_t name_len)
{
    static const char* const instance_ext[] = { VK_KHR_SURFACE_EXTENSION_NAME, VK_EXT_METAL_SURFACE_EXTENSION_NAME };
    static const char* const device_ext[] = { VK_KHR_SWAPCHAIN_EXTENSION_NAME };
    struct vkd3d_instance_create_info ii;
    memset(&ii, 0, sizeof ii);
    ii.type = VKD3D_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    ii.pfn_signal_event = ld_apple_signal_event;
    ii.wchar_size = sizeof(WCHAR);
    ii.pfn_vkGetInstanceProcAddr = vkGetInstanceProcAddr;
    ii.instance_extensions = instance_ext;
    ii.instance_extension_count = 2;
    struct vkd3d_device_create_info di;
    memset(&di, 0, sizeof di);
    di.type = VKD3D_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
    di.minimum_feature_level = D3D_FEATURE_LEVEL_11_0;
    di.instance_create_info = &ii;
    di.device_extensions = device_ext;
    di.device_extension_count = 1;
    *dev = NULL;
    const HRESULT hr = vkd3d_create_device(&di, &IID_ID3D12Device, (void**)dev);
    if (FAILED(hr) || !*dev) {
        fprintf(stderr, "[apple] vkd3d device not made (hr 0x%08x)\n", (unsigned)hr);
        return 0;
    }
    VkInstance inst = vkd3d_instance_get_vk_instance(vkd3d_instance_from_device(*dev));
    VkPhysicalDevice pd = vkd3d_get_vk_physical_device(*dev);
    PFN_vkGetPhysicalDeviceProperties props_fn =
        (PFN_vkGetPhysicalDeviceProperties)vkGetInstanceProcAddr(inst, "vkGetPhysicalDeviceProperties");
    PFN_vkGetPhysicalDeviceMemoryProperties mem_fn =
        (PFN_vkGetPhysicalDeviceMemoryProperties)vkGetInstanceProcAddr(inst, "vkGetPhysicalDeviceMemoryProperties");
    VkPhysicalDeviceProperties p;
    memset(&p, 0, sizeof p);
    if (props_fn) props_fn(pd, &p);
    unsigned long long heap = 0;
    if (mem_fn) {
        VkPhysicalDeviceMemoryProperties mp;
        mem_fn(pd, &mp);
        for (uint32_t h = 0; h < mp.memoryHeapCount; h++)
            if ((mp.memoryHeaps[h].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT) && mp.memoryHeaps[h].size > heap)
                heap = mp.memoryHeaps[h].size;
    }
    *vram_mb = heap >> 20;
    *vendor = p.vendorID;
    if (name && name_len) {
        const size_t n = mbstowcs(name, p.deviceName, name_len - 1);
        name[n == (size_t)-1 ? 0 : n] = 0;
    }
    printf("[rsx] live-draw GPU: %s (%llu MB working set), vkd3d on MoltenVK\n", p.deviceName, *vram_mb);
    printf("[gpu-caps] Apple (vendor 0x%04X device 0x%04X), Vulkan %u.%u.%u, driver 0x%08X\n", p.vendorID, p.deviceID,
           VK_API_VERSION_MAJOR(p.apiVersion), VK_API_VERSION_MINOR(p.apiVersion), VK_API_VERSION_PATCH(p.apiVersion),
           p.driverVersion);
    return 1;
}

#endif
