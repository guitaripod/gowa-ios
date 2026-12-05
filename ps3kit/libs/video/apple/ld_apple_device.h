/* The Apple host's side of the live draw engine (PS3_LD_VKD3D builds). */
#ifndef PS3_LD_APPLE_DEVICE_H
#define PS3_LD_APPLE_DEVICE_H
#ifdef __cplusplus
extern "C" {
#endif

/** The CAMetalLayer the engine presents into and its drawable size in pixels; call before rsx_live_draw_init. NULL: headless. */
void rsx_live_draw_apple_set_layer(void* metal_layer, unsigned width_px, unsigned height_px);

#ifdef __cplusplus
}
#endif
#endif
