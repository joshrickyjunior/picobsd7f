/*
 * drm_shim.h -- minimal stand-in for xf86drm.h, xf86drmMode.h and
 * intel_bufmgr.h, for the BSD-ABI build of xmicro.
 *
 * Names, struct layouts and function prototypes match libdrm, so xmicro.c
 * only needs its three libdrm includes replaced by this header.
 * Values are passed to the kernel with the Linux ioctl numbers the kernel
 * emulation already handles.
 */
#ifndef DRM_SHIM_H
#define DRM_SHIM_H

#include <stdint.h>
#include <stddef.h>

/* ---- generic DRM event (from drm.h) ---- */
struct drm_event {
    uint32_t type;
    uint32_t length;
};
#define DRM_EVENT_VBLANK        0x01
#define DRM_EVENT_FLIP_COMPLETE 0x02

struct drm_event_vblank {
    struct drm_event base;
    uint64_t user_data;
    uint32_t tv_sec;
    uint32_t tv_usec;
    uint32_t sequence;
    uint32_t crtc_id;
};

/* ---- mode info (same layout as struct drm_mode_modeinfo) ---- */
#define DRM_DISPLAY_MODE_LEN 32
#define DRM_MODE_TYPE_DRIVER    (1u << 6)
#define DRM_MODE_TYPE_PREFERRED (1u << 3)
#define DRM_MODE_TYPE_DEFAULT   (1u << 7)

typedef struct _drmModeModeInfo {
    uint32_t clock;
    uint16_t hdisplay, hsync_start, hsync_end, htotal, hskew;
    uint16_t vdisplay, vsync_start, vsync_end, vtotal, vscan;
    uint32_t vrefresh;
    uint32_t flags;
    uint32_t type;
    char name[DRM_DISPLAY_MODE_LEN];
} drmModeModeInfo;

typedef enum {
    DRM_MODE_CONNECTED = 1,
    DRM_MODE_DISCONNECTED = 2,
    DRM_MODE_UNKNOWNCONNECTION = 3
} drmModeConnection;

#define DRM_MODE_PAGE_FLIP_EVENT 0x01

/* ---- KMS objects ---- */
typedef struct _drmModeRes {
    int count_fbs;
    uint32_t *fbs;
    int count_crtcs;
    uint32_t *crtcs;
    int count_connectors;
    uint32_t *connectors;
    int count_encoders;
    uint32_t *encoders;
    uint32_t min_width, max_width;
    uint32_t min_height, max_height;
} drmModeRes, *drmModeResPtr;

typedef struct _drmModeCrtc {
    uint32_t crtc_id;
    uint32_t buffer_id;
    uint32_t x, y;
    uint32_t width, height;
    int mode_valid;
    drmModeModeInfo mode;
    int gamma_size;
} drmModeCrtc, *drmModeCrtcPtr;

typedef struct _drmModeEncoder {
    uint32_t encoder_id;
    uint32_t encoder_type;
    uint32_t crtc_id;
    uint32_t possible_crtcs;
    uint32_t possible_clones;
} drmModeEncoder, *drmModeEncoderPtr;

typedef struct _drmModeConnector {
    uint32_t connector_id;
    uint32_t encoder_id;
    uint32_t connector_type;
    uint32_t connector_type_id;
    drmModeConnection connection;
    uint32_t mmWidth, mmHeight;
    uint32_t subpixel;
    int count_modes;
    drmModeModeInfo *modes;
    int count_props;
    uint32_t *props;
    uint64_t *prop_values;
    int count_encoders;
    uint32_t *encoders;
} drmModeConnector, *drmModeConnectorPtr;

/* ---- KMS functions ---- */
int drmSetMaster(int fd);
int drmDropMaster(int fd);

drmModeRes *drmModeGetResources(int fd);
void drmModeFreeResources(drmModeRes *ptr);
drmModeConnector *drmModeGetConnector(int fd, uint32_t connector_id);
void drmModeFreeConnector(drmModeConnector *ptr);
drmModeEncoder *drmModeGetEncoder(int fd, uint32_t encoder_id);
void drmModeFreeEncoder(drmModeEncoder *ptr);
drmModeCrtc *drmModeGetCrtc(int fd, uint32_t crtc_id);
void drmModeFreeCrtc(drmModeCrtc *ptr);

int drmModeAddFB(int fd, uint32_t width, uint32_t height, uint8_t depth,
                 uint8_t bpp, uint32_t pitch, uint32_t bo_handle,
                 uint32_t *buf_id);
int drmModeRmFB(int fd, uint32_t bufferId);
int drmModeSetCrtc(int fd, uint32_t crtcId, uint32_t bufferId,
                   uint32_t x, uint32_t y, uint32_t *connectors,
                   int count, drmModeModeInfo *mode);
int drmModePageFlip(int fd, uint32_t crtc_id, uint32_t fb_id,
                    uint32_t flags, void *user_data);

/* ---- libdrm_intel GEM buffer manager subset ---- */
typedef struct _drm_intel_bufmgr drm_intel_bufmgr;

typedef struct _drm_intel_bo {
    uint32_t handle;
    uint32_t size;
    unsigned char *virtual;   /* set by drm_intel_gem_bo_map_gtt */
    uint32_t map_len;
    struct _drm_intel_bufmgr *bufmgr;
    int refcount;
} drm_intel_bo;

drm_intel_bufmgr *drm_intel_bufmgr_gem_init(int fd, int batch_size);
void drm_intel_bufmgr_destroy(drm_intel_bufmgr *bufmgr);
drm_intel_bo *drm_intel_bo_alloc(drm_intel_bufmgr *bufmgr, const char *name,
                                 unsigned long size, unsigned int alignment);
int drm_intel_bo_flink(drm_intel_bo *bo, uint32_t *name);
int drm_intel_gem_bo_map_gtt(drm_intel_bo *bo);
int drm_intel_gem_bo_unmap_gtt(drm_intel_bo *bo);
void drm_intel_bo_unreference(drm_intel_bo *bo);

#endif /* DRM_SHIM_H */
