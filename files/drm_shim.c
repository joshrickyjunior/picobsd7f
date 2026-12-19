/*
 * drm_shim.c -- replace the libdrm and libdrm_intel functions used by xmicro
 * with direct DRM ioctl calls.
 *
 * The ioctl request numbers are the Linux values (same encoding the kernel
 * emulation uses). Structs have the exact kernel ABI layout.
 */
#include "drm_shim.h"
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <sys/mman.h>

/* ---- Linux _IOC encoding and DRM ioctl numbers ---- */
#define SHIM_IOC(dir, type, nr, size) \
    (((uint32_t)(dir) << 30) | ((uint32_t)(size) << 16) | \
     ((uint32_t)(type) << 8) | (uint32_t)(nr))
#define SHIM_IO(nr)        SHIM_IOC(0, 'd', (nr), 0)
#define SHIM_IOW(nr, t)    SHIM_IOC(1, 'd', (nr), sizeof(t))
#define SHIM_IOWR(nr, t)   SHIM_IOC(3, 'd', (nr), sizeof(t))

/* kernel-side argument structs */
struct shim_card_res {
    uint64_t fb_id_ptr, crtc_id_ptr, connector_id_ptr, encoder_id_ptr;
    uint32_t count_fbs, count_crtcs, count_connectors, count_encoders;
    uint32_t min_width, max_width, min_height, max_height;
};
struct shim_get_encoder {
    uint32_t encoder_id, encoder_type, crtc_id, possible_crtcs, possible_clones;
};
struct shim_get_connector {
    uint64_t encoders_ptr, modes_ptr, props_ptr, prop_values_ptr;
    uint32_t count_modes, count_props, count_encoders;
    uint32_t encoder_id, connector_id, connector_type, connector_type_id;
    uint32_t connection, mm_width, mm_height, subpixel, pad;
};
struct shim_crtc {
    uint64_t set_connectors_ptr;
    uint32_t count_connectors;
    uint32_t crtc_id, fb_id, x, y, gamma_size, mode_valid;
    drmModeModeInfo mode;
};
struct shim_fb_cmd {
    uint32_t fb_id, width, height, pitch, bpp, depth, handle;
};
struct shim_page_flip {
    uint32_t crtc_id, fb_id, flags, reserved;
    uint64_t user_data;
};
struct shim_gem_flink { uint32_t handle, name; };
struct shim_gem_close { uint32_t handle, pad; };
struct shim_gem_create { uint64_t size; uint32_t handle, pad; };
struct shim_gem_mmap_gtt { uint32_t handle, pad; uint64_t offset; };

#define SHIM_DRM_IOCTL_SET_MASTER         SHIM_IO(0x1e)
#define SHIM_DRM_IOCTL_DROP_MASTER        SHIM_IO(0x1f)
#define SHIM_DRM_IOCTL_MODE_GETRESOURCES  SHIM_IOWR(0xa0, struct shim_card_res)
#define SHIM_DRM_IOCTL_MODE_GETCRTC       SHIM_IOWR(0xa1, struct shim_crtc)
#define SHIM_DRM_IOCTL_MODE_SETCRTC       SHIM_IOWR(0xa2, struct shim_crtc)
#define SHIM_DRM_IOCTL_MODE_GETENCODER    SHIM_IOWR(0xa6, struct shim_get_encoder)
#define SHIM_DRM_IOCTL_MODE_GETCONNECTOR  SHIM_IOWR(0xa7, struct shim_get_connector)
#define SHIM_DRM_IOCTL_MODE_ADDFB         SHIM_IOWR(0xae, struct shim_fb_cmd)
#define SHIM_DRM_IOCTL_MODE_RMFB          SHIM_IOWR(0xaf, uint32_t)
#define SHIM_DRM_IOCTL_MODE_PAGE_FLIP     SHIM_IOWR(0xb0, struct shim_page_flip)
#define SHIM_DRM_IOCTL_GEM_CLOSE          SHIM_IOW(0x09, struct shim_gem_close)
#define SHIM_DRM_IOCTL_GEM_FLINK          SHIM_IOWR(0x0a, struct shim_gem_flink)
#define SHIM_DRM_COMMAND_BASE             0x40
#define SHIM_DRM_IOCTL_I915_GEM_CREATE    \
    SHIM_IOWR(SHIM_DRM_COMMAND_BASE + 0x1b, struct shim_gem_create)
#define SHIM_DRM_IOCTL_I915_GEM_MMAP_GTT  \
    SHIM_IOWR(SHIM_DRM_COMMAND_BASE + 0x24, struct shim_gem_mmap_gtt)

#define SHIM_MAP_SHARED 1
#define SHIM_PROT_READ  1
#define SHIM_PROT_WRITE 2

static int shim_errno(void) { return errno ? errno : EINVAL; }

/* ---- master ---- */
int drmSetMaster(int fd)
{
    return ioctl(fd, SHIM_DRM_IOCTL_SET_MASTER, 0) == 0 ? 0 : shim_errno();
}

int drmDropMaster(int fd)
{
    return ioctl(fd, SHIM_DRM_IOCTL_DROP_MASTER, 0) == 0 ? 0 : shim_errno();
}

/* ---- resources ---- */
drmModeRes *drmModeGetResources(int fd)
{
    struct shim_card_res r;
    drmModeRes *res;

    memset(&r, 0, sizeof r);
    if (ioctl(fd, SHIM_DRM_IOCTL_MODE_GETRESOURCES, &r) != 0)
        return NULL;
    res = (drmModeRes *)calloc(1, sizeof *res);
    if (!res) return NULL;
    res->count_fbs = (int)r.count_fbs;
    res->count_crtcs = (int)r.count_crtcs;
    res->count_connectors = (int)r.count_connectors;
    res->count_encoders = (int)r.count_encoders;
    res->min_width = r.min_width; res->max_width = r.max_width;
    res->min_height = r.min_height; res->max_height = r.max_height;

    if (res->count_fbs) res->fbs = (uint32_t *)calloc((size_t)res->count_fbs, 4);
    if (res->count_crtcs) res->crtcs = (uint32_t *)calloc((size_t)res->count_crtcs, 4);
    if (res->count_connectors) res->connectors = (uint32_t *)calloc((size_t)res->count_connectors, 4);
    if (res->count_encoders) res->encoders = (uint32_t *)calloc((size_t)res->count_encoders, 4);
    if ((res->count_fbs && !res->fbs) || (res->count_crtcs && !res->crtcs) ||
        (res->count_connectors && !res->connectors) ||
        (res->count_encoders && !res->encoders)) {
        drmModeFreeResources(res);
        return NULL;
    }
    r.fb_id_ptr = (uint64_t)(uintptr_t)res->fbs;
    r.crtc_id_ptr = (uint64_t)(uintptr_t)res->crtcs;
    r.connector_id_ptr = (uint64_t)(uintptr_t)res->connectors;
    r.encoder_id_ptr = (uint64_t)(uintptr_t)res->encoders;
    if (ioctl(fd, SHIM_DRM_IOCTL_MODE_GETRESOURCES, &r) != 0) {
        drmModeFreeResources(res);
        return NULL;
    }
    return res;
}

void drmModeFreeResources(drmModeRes *ptr)
{
    if (!ptr) return;
    free(ptr->fbs); free(ptr->crtcs); free(ptr->connectors); free(ptr->encoders);
    free(ptr);
}

/* ---- encoder ---- */
drmModeEncoder *drmModeGetEncoder(int fd, uint32_t encoder_id)
{
    struct shim_get_encoder e;
    drmModeEncoder *enc;

    memset(&e, 0, sizeof e);
    e.encoder_id = encoder_id;
    if (ioctl(fd, SHIM_DRM_IOCTL_MODE_GETENCODER, &e) != 0)
        return NULL;
    enc = (drmModeEncoder *)calloc(1, sizeof *enc);
    if (!enc) return NULL;
    enc->encoder_id = e.encoder_id;
    enc->encoder_type = e.encoder_type;
    enc->crtc_id = e.crtc_id;
    enc->possible_crtcs = e.possible_crtcs;
    enc->possible_clones = e.possible_clones;
    return enc;
}

void drmModeFreeEncoder(drmModeEncoder *ptr) { free(ptr); }

/* ---- connector ---- */
drmModeConnector *drmModeGetConnector(int fd, uint32_t connector_id)
{
    struct shim_get_connector c;
    drmModeConnector *conn;

    memset(&c, 0, sizeof c);
    c.connector_id = connector_id;
    c.count_modes = 0;
    c.count_props = 0;
    c.count_encoders = 0;
    if (ioctl(fd, SHIM_DRM_IOCTL_MODE_GETCONNECTOR, &c) != 0)
        return NULL;
    conn = (drmModeConnector *)calloc(1, sizeof *conn);
    if (!conn) return NULL;
    if (c.count_modes > 0) {
        conn->modes = (drmModeModeInfo *)calloc((size_t)c.count_modes, sizeof *conn->modes);
        if (!conn->modes) { free(conn); return NULL; }
    }
    if (c.count_encoders > 0) {
        conn->encoders = (uint32_t *)calloc((size_t)c.count_encoders, 4);
        if (!conn->encoders) {
            free(conn->modes); free(conn); return NULL;
        }
    }
    {
        uint32_t n_modes = (uint32_t)(conn->modes ? c.count_modes : 0);
        uint32_t n_enc = (uint32_t)(conn->encoders ? c.count_encoders : 0);
        c.modes_ptr = (uint64_t)(uintptr_t)conn->modes;
        c.encoders_ptr = (uint64_t)(uintptr_t)conn->encoders;
        c.count_modes = n_modes;
        c.count_encoders = n_enc;
        if (ioctl(fd, SHIM_DRM_IOCTL_MODE_GETCONNECTOR, &c) != 0) {
            free(conn->modes); free(conn->encoders); free(conn);
            return NULL;
        }
    }
    conn->connector_id = c.connector_id;
    conn->encoder_id = c.encoder_id;
    conn->connector_type = c.connector_type;
    conn->connector_type_id = c.connector_type_id;
    conn->connection = (drmModeConnection)c.connection;
    conn->mmWidth = c.mm_width;
    conn->mmHeight = c.mm_height;
    conn->subpixel = c.subpixel;
    conn->count_modes = (int)c.count_modes;
    conn->count_encoders = (int)c.count_encoders;
    conn->count_props = 0;
    /* If the kernel reported no modes but gave no buffer, still return conn. */
    return conn;
}

void drmModeFreeConnector(drmModeConnector *ptr)
{
    if (!ptr) return;
    free(ptr->modes); free(ptr->props); free(ptr->prop_values);
    free(ptr->encoders);
    free(ptr);
}

/* ---- crtc state ---- */
drmModeCrtc *drmModeGetCrtc(int fd, uint32_t crtc_id)
{
    struct shim_crtc c;
    drmModeCrtc *out;

    memset(&c, 0, sizeof c);
    c.crtc_id = crtc_id;
    if (ioctl(fd, SHIM_DRM_IOCTL_MODE_GETCRTC, &c) != 0)
        return NULL;
    out = (drmModeCrtc *)calloc(1, sizeof *out);
    if (!out) return NULL;
    out->crtc_id = c.crtc_id;
    out->buffer_id = c.fb_id;
    out->x = c.x;
    out->y = c.y;
    out->mode_valid = (int)c.mode_valid;
    out->mode = c.mode;
    out->width = c.mode.hdisplay;
    out->height = c.mode.vdisplay;
    out->gamma_size = (int)c.gamma_size;
    return out;
}

void drmModeFreeCrtc(drmModeCrtc *ptr) { free(ptr); }

/* ---- framebuffer and modeset ---- */
int drmModeAddFB(int fd, uint32_t width, uint32_t height, uint8_t depth,
                 uint8_t bpp, uint32_t pitch, uint32_t bo_handle,
                 uint32_t *buf_id)
{
    struct shim_fb_cmd f;

    memset(&f, 0, sizeof f);
    f.width = width; f.height = height;
    f.depth = depth; f.bpp = bpp;
    f.pitch = pitch; f.handle = bo_handle;
    if (ioctl(fd, SHIM_DRM_IOCTL_MODE_ADDFB, &f) != 0)
        return shim_errno();
    if (buf_id) *buf_id = f.fb_id;
    return 0;
}

int drmModeRmFB(int fd, uint32_t bufferId)
{
    uint32_t id = bufferId;
    if (ioctl(fd, SHIM_DRM_IOCTL_MODE_RMFB, &id) != 0)
        return shim_errno();
    return 0;
}

int drmModeSetCrtc(int fd, uint32_t crtcId, uint32_t bufferId,
                   uint32_t x, uint32_t y, uint32_t *connectors,
                   int count, drmModeModeInfo *mode)
{
    struct shim_crtc c;

    memset(&c, 0, sizeof c);
    c.set_connectors_ptr = (uint64_t)(uintptr_t)connectors;
    c.count_connectors = (uint32_t)count;
    c.crtc_id = crtcId;
    c.fb_id = bufferId;
    c.x = x;
    c.y = y;
    if (mode) {
        c.mode_valid = 1;
        c.mode = *mode;
    }
    if (ioctl(fd, SHIM_DRM_IOCTL_MODE_SETCRTC, &c) != 0)
        return shim_errno();
    return 0;
}

int drmModePageFlip(int fd, uint32_t crtc_id, uint32_t fb_id,
                    uint32_t flags, void *user_data)
{
    struct shim_page_flip pf;

    memset(&pf, 0, sizeof pf);
    pf.crtc_id = crtc_id;
    pf.fb_id = fb_id;
    pf.flags = flags;
    pf.user_data = (uint64_t)(uintptr_t)user_data;
    if (ioctl(fd, SHIM_DRM_IOCTL_MODE_PAGE_FLIP, &pf) != 0)
        return shim_errno();
    return 0;
}

/* ---- libdrm_intel GEM buffer manager subset ---- */
struct _drm_intel_bufmgr {
    int fd;
};

drm_intel_bufmgr *drm_intel_bufmgr_gem_init(int fd, int batch_size)
{
    drm_intel_bufmgr *bm = (drm_intel_bufmgr *)calloc(1, sizeof *bm);
    (void)batch_size;
    if (!bm) { errno = ENOMEM; return NULL; }
    bm->fd = fd;
    return bm;
}

void drm_intel_bufmgr_destroy(drm_intel_bufmgr *bufmgr)
{
    free(bufmgr);
}

drm_intel_bo *drm_intel_bo_alloc(drm_intel_bufmgr *bufmgr, const char *name,
                                 unsigned long size, unsigned int alignment)
{
    struct shim_gem_create c;
    drm_intel_bo *bo;

    (void)name;
    if (alignment < 4096) alignment = 4096;
    size = (size + alignment - 1) & ~(unsigned long)(alignment - 1);
    memset(&c, 0, sizeof c);
    c.size = (uint64_t)size;
    if (ioctl(bufmgr->fd, SHIM_DRM_IOCTL_I915_GEM_CREATE, &c) != 0)
        return NULL;
    bo = (drm_intel_bo *)calloc(1, sizeof *bo);
    if (!bo) {
        struct shim_gem_close cl;
        cl.handle = c.handle; cl.pad = 0;
        (void)ioctl(bufmgr->fd, SHIM_DRM_IOCTL_GEM_CLOSE, &cl);
        errno = ENOMEM;
        return NULL;
    }
    bo->handle = c.handle;
    bo->size = (uint32_t)size;
    bo->virtual = NULL;
    bo->map_len = 0;
    bo->bufmgr = bufmgr;
    bo->refcount = 1;
    return bo;
}

int drm_intel_bo_flink(drm_intel_bo *bo, uint32_t *name)
{
    struct shim_gem_flink f;

    if (!bo || !name) { errno = EINVAL; return -EINVAL; }
    memset(&f, 0, sizeof f);
    f.handle = bo->handle;
    if (ioctl(bo->bufmgr->fd, SHIM_DRM_IOCTL_GEM_FLINK, &f) != 0)
        return -shim_errno();
    *name = f.name;
    return 0;
}

int drm_intel_gem_bo_map_gtt(drm_intel_bo *bo)
{
    struct shim_gem_mmap_gtt m;
    void *p;

    if (!bo) { errno = EINVAL; return -EINVAL; }
    if (bo->virtual) return 0;
    memset(&m, 0, sizeof m);
    m.handle = bo->handle;
    if (ioctl(bo->bufmgr->fd, SHIM_DRM_IOCTL_I915_GEM_MMAP_GTT, &m) != 0)
        return -shim_errno();
    p = mmap(NULL, bo->size, SHIM_PROT_READ | SHIM_PROT_WRITE,
             SHIM_MAP_SHARED, bo->bufmgr->fd, (long)m.offset);
    if (p == (void *)-1)
        return -shim_errno();
    bo->virtual = (unsigned char *)p;
    bo->map_len = bo->size;
    return 0;
}

int drm_intel_gem_bo_unmap_gtt(drm_intel_bo *bo)
{
    if (!bo) return 0;
    if (!bo->virtual) return 0;
    if (munmap(bo->virtual, bo->map_len) != 0)
        return -shim_errno();
    bo->virtual = NULL;
    bo->map_len = 0;
    return 0;
}

void drm_intel_bo_unreference(drm_intel_bo *bo)
{
    if (!bo) return;
    if (--bo->refcount > 0) return;
    if (bo->virtual)
        (void)drm_intel_gem_bo_unmap_gtt(bo);
    if (bo->bufmgr) {
        struct shim_gem_close cl;
        cl.handle = bo->handle; cl.pad = 0;
        (void)ioctl(bo->bufmgr->fd, SHIM_DRM_IOCTL_GEM_CLOSE, &cl);
    }
    free(bo);
}
