/* The few DXGI 1.5/1.6 names the engine uses outside its Windows-only device
 * setup: vkd3d ships DXGI up to 1.4. The swap chain on Apple is an
 * IDXGISwapChain3 (ld_apple_device.c); AMD's FSR3 proxy, which would be an
 * IDXGISwapChain4, never loads there. */
#ifndef PS3_LD_APPLE_DXGI1_6_H
#define PS3_LD_APPLE_DXGI1_6_H
typedef IDXGISwapChain3 IDXGISwapChain4;
struct DXGI_FRAME_STATISTICS {
    UINT PresentCount;
    UINT PresentRefreshCount;
    UINT SyncRefreshCount;
    LARGE_INTEGER SyncQPCTime;
    LARGE_INTEGER SyncGPUTime;
};
#ifndef DXGI_PRESENT_ALLOW_TEARING
#define DXGI_PRESENT_ALLOW_TEARING 0x00000200u

/** The vkd3d device on MoltenVK, its GPU's memory in MB, vendor id and name; 0 when there is none (ld_apple_device.c). */
int ld_apple_device_create(ID3D12Device** dev, unsigned long long* vram_mb, unsigned* vendor, wchar_t* name, size_t name_len);
/** The swap chain for desc on queue: presenting into the host's CAMetalLayer, or headless without one; 0 on failure. */
int ld_apple_swapchain_create(ID3D12Device* dev, ID3D12CommandQueue* queue, const DXGI_SWAP_CHAIN_DESC1* desc,
                              int vsync, IDXGISwapChain3** out);
#endif
#define DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING 2048
typedef enum { DXGI_FEATURE_PRESENT_ALLOW_TEARING = 0 } DXGI_FEATURE;
typedef enum {
    DXGI_GPU_PREFERENCE_UNSPECIFIED = 0,
    DXGI_GPU_PREFERENCE_MINIMUM_POWER = 1,
    DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE = 2
} DXGI_GPU_PREFERENCE;

/** The vkd3d device on MoltenVK, its GPU's memory in MB, vendor id and name; 0 when there is none (ld_apple_device.c). */
int ld_apple_device_create(ID3D12Device** dev, unsigned long long* vram_mb, unsigned* vendor, wchar_t* name, size_t name_len);
/** The swap chain for desc on queue: presenting into the host's CAMetalLayer, or headless without one; 0 on failure. */
int ld_apple_swapchain_create(ID3D12Device* dev, ID3D12CommandQueue* queue, const DXGI_SWAP_CHAIN_DESC1* desc,
                              int vsync, IDXGISwapChain3** out);
#endif
