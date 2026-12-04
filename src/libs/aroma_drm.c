/*
 * Copyright (C) 2011-2026 AROMA Installer Contributors
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *      http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

/*
 * Self-contained Linux DRM/KMS Graphics Backend for AROMA Installer
 * Uses Linux kernel DRM UAPI ioctls directly with zero external dependencies.
 */

#include <errno.h>
#include <fcntl.h>
#include <linux/types.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

#include "aroma_drm.h"

/* ================= Linux Kernel DRM UAPI Definitions ================= */

#define AROMA_DRM_IOCTL_BASE            'd'
#define AROMA_DRM_IO(nr)                _IO(AROMA_DRM_IOCTL_BASE, nr)
#define AROMA_DRM_IOW(nr, type)         _IOW(AROMA_DRM_IOCTL_BASE, nr, type)
#define AROMA_DRM_IOWR(nr, type)        _IOWR(AROMA_DRM_IOCTL_BASE, nr, type)

#define AROMA_DRM_CLIENT_CAP_UNIVERSAL_PLANES 2
#define AROMA_DRM_CLIENT_CAP_ATOMIC           3

#define AROMA_DRM_MODE_CONNECTED        1
#define AROMA_DRM_MODE_TYPE_PREFERRED   (1 << 3)
#define AROMA_DRM_DISPLAY_MODE_LEN      32
#define AROMA_DRM_PROP_NAME_LEN         32

#define AROMA_DRM_MODE_CONNECTOR_LVDS   7
#define AROMA_DRM_MODE_CONNECTOR_eDP    14
#define AROMA_DRM_MODE_CONNECTOR_DSI    16
#define AROMA_DRM_MODE_CONNECTOR_DPI    17

#define AROMA_DRM_MODE_OBJECT_CRTC      0xccccccccU
#define AROMA_DRM_MODE_OBJECT_CONNECTOR 0xc0c0c0c0U
#define AROMA_DRM_MODE_OBJECT_PLANE     0xeeeeeeeeU

#define AROMA_DRM_PLANE_TYPE_PRIMARY    1

#define AROMA_DRM_MODE_ATOMIC_ALLOW_MODESET 0x0400U

#define AROMA_FOURCC(a, b, c, d) \
  ((uint32_t)(a) | ((uint32_t)(b) << 8) | ((uint32_t)(c) << 16) | ((uint32_t)(d) << 24))

#define AROMA_DRM_FORMAT_RGB565         AROMA_FOURCC('R', 'G', '1', '6')
#define AROMA_DRM_FORMAT_XRGB8888       AROMA_FOURCC('X', 'R', '2', '4')
#define AROMA_DRM_FORMAT_ARGB8888       AROMA_FOURCC('A', 'R', '2', '4')
#define AROMA_DRM_FORMAT_XBGR8888       AROMA_FOURCC('X', 'B', '2', '4')
#define AROMA_DRM_FORMAT_ABGR8888       AROMA_FOURCC('A', 'B', '2', '4')
#define AROMA_DRM_FORMAT_RGBX8888       AROMA_FOURCC('R', 'X', '2', '4')
#define AROMA_DRM_FORMAT_RGBA8888       AROMA_FOURCC('R', 'A', '2', '4')
#define AROMA_DRM_FORMAT_BGRX8888       AROMA_FOURCC('B', 'X', '2', '4')
#define AROMA_DRM_FORMAT_BGRA8888       AROMA_FOURCC('B', 'A', '2', '4')

struct aroma_drm_set_client_cap {
  __u64 capability;
  __u64 value;
};

struct aroma_drm_mode_card_res {
  __u64 fb_id_ptr;
  __u64 crtc_id_ptr;
  __u64 connector_id_ptr;
  __u64 encoder_id_ptr;
  __u32 count_fbs;
  __u32 count_crtcs;
  __u32 count_connectors;
  __u32 count_encoders;
  __u32 min_width;
  __u32 max_width;
  __u32 min_height;
  __u32 max_height;
};

struct aroma_drm_mode_modeinfo {
  __u32 clock;
  __u16 hdisplay;
  __u16 hsync_start;
  __u16 hsync_end;
  __u16 htotal;
  __u16 hskew;
  __u16 vdisplay;
  __u16 vsync_start;
  __u16 vsync_end;
  __u16 vtotal;
  __u16 vscan;
  __u32 vrefresh;
  __u32 flags;
  __u32 type;
  char  name[AROMA_DRM_DISPLAY_MODE_LEN];
};

struct aroma_drm_mode_crtc {
  __u64 set_connectors_ptr;
  __u32 count_connectors;
  __u32 crtc_id;
  __u32 fb_id;
  __u32 x;
  __u32 y;
  __u32 gamma_size;
  __u32 mode_valid;
  struct aroma_drm_mode_modeinfo mode;
};

struct aroma_drm_mode_get_encoder {
  __u32 encoder_id;
  __u32 encoder_type;
  __u32 crtc_id;
  __u32 possible_crtcs;
  __u32 possible_clones;
};

struct aroma_drm_mode_get_connector {
  __u64 encoders_ptr;
  __u64 modes_ptr;
  __u64 props_ptr;
  __u64 prop_values_ptr;
  __u32 count_modes;
  __u32 count_props;
  __u32 count_encoders;
  __u32 encoder_id;
  __u32 connector_id;
  __u32 connector_type;
  __u32 connector_type_id;
  __u32 connection;
  __u32 mm_width;
  __u32 mm_height;
  __u32 subpixel;
  __u32 pad;
};

struct aroma_drm_mode_fb_cmd {
  __u32 fb_id;
  __u32 width;
  __u32 height;
  __u32 pitch;
  __u32 bpp;
  __u32 depth;
  __u32 handle;
};

struct aroma_drm_mode_fb_cmd2 {
  __u32 fb_id;
  __u32 width;
  __u32 height;
  __u32 pixel_format;
  __u32 flags;
  __u32 handles[4];
  __u32 pitches[4];
  __u32 offsets[4];
  __u64 modifier[4];
};

struct aroma_drm_mode_create_dumb {
  __u32 height;
  __u32 width;
  __u32 bpp;
  __u32 flags;
  __u32 handle;
  __u32 pitch;
  __u64 size;
};

struct aroma_drm_mode_map_dumb {
  __u32 handle;
  __u32 pad;
  __u64 offset;
};

struct aroma_drm_mode_destroy_dumb {
  __u32 handle;
};

struct aroma_drm_mode_crtc_page_flip {
  __u32 crtc_id;
  __u32 fb_id;
  __u32 flags;
  __u32 reserved;
  __u64 user_data;
};

struct aroma_drm_clip_rect {
  unsigned short x1;
  unsigned short y1;
  unsigned short x2;
  unsigned short y2;
};

struct aroma_drm_mode_fb_dirty_cmd {
  __u32 fb_id;
  __u32 flags;
  __u32 color;
  __u32 num_clips;
  __u64 clips_ptr;
};

struct aroma_drm_mode_get_plane_res {
  __u64 plane_id_ptr;
  __u32 count_planes;
};

struct aroma_drm_mode_get_plane {
  __u32 plane_id;
  __u32 crtc_id;
  __u32 fb_id;
  __u32 possible_crtcs;
  __u32 gamma_size;
  __u32 count_format_types;
  __u64 format_type_ptr;
};

struct aroma_drm_mode_obj_get_properties {
  __u64 props_ptr;
  __u64 prop_values_ptr;
  __u32 count_props;
  __u32 obj_id;
  __u32 obj_type;
};

struct aroma_drm_mode_get_property {
  __u64 values_ptr;
  __u64 enum_blob_ptr;
  __u32 prop_id;
  __u32 flags;
  char  name[AROMA_DRM_PROP_NAME_LEN];
  __u32 count_values;
  __u32 count_enum_blobs;
};

struct aroma_drm_mode_create_blob {
  __u64 data;
  __u32 length;
  __u32 blob_id;
};

struct aroma_drm_mode_destroy_blob {
  __u32 blob_id;
};

struct aroma_drm_mode_atomic {
  __u32 flags;
  __u32 count_objs;
  __u64 objs_ptr;
  __u64 count_props_ptr;
  __u64 props_ptr;
  __u64 prop_values_ptr;
  __u64 reserved;
  __u64 user_data;
};

#define AROMA_DRM_IOCTL_SET_CLIENT_CAP      AROMA_DRM_IOW(0x0d, struct aroma_drm_set_client_cap)
#define AROMA_DRM_IOCTL_SET_MASTER          AROMA_DRM_IO(0x1e)
#define AROMA_DRM_IOCTL_DROP_MASTER         AROMA_DRM_IO(0x1f)
#define AROMA_DRM_IOCTL_MODE_GETRESOURCES   AROMA_DRM_IOWR(0xA0, struct aroma_drm_mode_card_res)
#define AROMA_DRM_IOCTL_MODE_GETCRTC        AROMA_DRM_IOWR(0xA1, struct aroma_drm_mode_crtc)
#define AROMA_DRM_IOCTL_MODE_SETCRTC        AROMA_DRM_IOWR(0xA2, struct aroma_drm_mode_crtc)
#define AROMA_DRM_IOCTL_MODE_GETENCODER     AROMA_DRM_IOWR(0xA6, struct aroma_drm_mode_get_encoder)
#define AROMA_DRM_IOCTL_MODE_GETCONNECTOR   AROMA_DRM_IOWR(0xA7, struct aroma_drm_mode_get_connector)
#define AROMA_DRM_IOCTL_MODE_GETPROPERTY    AROMA_DRM_IOWR(0xAA, struct aroma_drm_mode_get_property)
#define AROMA_DRM_IOCTL_MODE_ADDFB          AROMA_DRM_IOWR(0xAE, struct aroma_drm_mode_fb_cmd)
#define AROMA_DRM_IOCTL_MODE_RMFB           AROMA_DRM_IOWR(0xAF, unsigned int)
#define AROMA_DRM_IOCTL_MODE_PAGE_FLIP      AROMA_DRM_IOWR(0xB0, struct aroma_drm_mode_crtc_page_flip)
#define AROMA_DRM_IOCTL_MODE_DIRTYFB        AROMA_DRM_IOWR(0xB1, struct aroma_drm_mode_fb_dirty_cmd)
#define AROMA_DRM_IOCTL_MODE_CREATE_DUMB    AROMA_DRM_IOWR(0xB2, struct aroma_drm_mode_create_dumb)
#define AROMA_DRM_IOCTL_MODE_MAP_DUMB       AROMA_DRM_IOWR(0xB3, struct aroma_drm_mode_map_dumb)
#define AROMA_DRM_IOCTL_MODE_DESTROY_DUMB   AROMA_DRM_IOWR(0xB4, struct aroma_drm_mode_destroy_dumb)
#define AROMA_DRM_IOCTL_MODE_GETPLANERES    AROMA_DRM_IOWR(0xB5, struct aroma_drm_mode_get_plane_res)
#define AROMA_DRM_IOCTL_MODE_GETPLANE       AROMA_DRM_IOWR(0xB6, struct aroma_drm_mode_get_plane)
#define AROMA_DRM_IOCTL_MODE_ADDFB2         AROMA_DRM_IOWR(0xB8, struct aroma_drm_mode_fb_cmd2)
#define AROMA_DRM_IOCTL_MODE_OBJ_GETPROPS   AROMA_DRM_IOWR(0xB9, struct aroma_drm_mode_obj_get_properties)
#define AROMA_DRM_IOCTL_MODE_ATOMIC         AROMA_DRM_IOWR(0xBC, struct aroma_drm_mode_atomic)
#define AROMA_DRM_IOCTL_MODE_CREATEPROPBLOB AROMA_DRM_IOWR(0xBD, struct aroma_drm_mode_create_blob)
#define AROMA_DRM_IOCTL_MODE_DESTROYPROPBLOB AROMA_DRM_IOWR(0xBE, struct aroma_drm_mode_destroy_blob)

/* ================= Internal Helpers ================= */

static int drm_ioctl_retry(int fd, unsigned long req, void * arg) {
  int ret;
  do {
    ret = ioctl(fd, req, arg);
  } while (ret == -1 && (errno == EINTR || errno == EAGAIN));
  return ret;
}

static int drm_set_client_cap(int fd, uint64_t cap, uint64_t val) {
  struct aroma_drm_set_client_cap req;
  memset(&req, 0, sizeof(req));
  req.capability = cap;
  req.value      = val;
  return drm_ioctl_retry(fd, AROMA_DRM_IOCTL_SET_CLIENT_CAP, &req);
}

static uint32_t drm_find_prop(int fd, uint32_t obj_id, uint32_t obj_type,
                              const char * name, uint64_t * out_val) {
  struct aroma_drm_mode_obj_get_properties props;
  memset(&props, 0, sizeof(props));
  props.obj_id   = obj_id;
  props.obj_type = obj_type;

  if (drm_ioctl_retry(fd, AROMA_DRM_IOCTL_MODE_OBJ_GETPROPS, &props) != 0 ||
      props.count_props == 0) {
    return 0;
  }

  uint32_t * prop_ids  = (uint32_t *) calloc(props.count_props, sizeof(uint32_t));
  uint64_t * prop_vals = (uint64_t *) calloc(props.count_props, sizeof(uint64_t));
  if (!prop_ids || !prop_vals) {
    free(prop_ids);
    free(prop_vals);
    return 0;
  }

  props.props_ptr       = (uint64_t)(uintptr_t) prop_ids;
  props.prop_values_ptr = (uint64_t)(uintptr_t) prop_vals;

  uint32_t found = 0;
  if (drm_ioctl_retry(fd, AROMA_DRM_IOCTL_MODE_OBJ_GETPROPS, &props) == 0) {
    uint32_t i;
    for (i = 0; i < props.count_props; i++) {
      struct aroma_drm_mode_get_property gp;
      memset(&gp, 0, sizeof(gp));
      gp.prop_id = prop_ids[i];
      if (drm_ioctl_retry(fd, AROMA_DRM_IOCTL_MODE_GETPROPERTY, &gp) == 0) {
        if (strcmp(gp.name, name) == 0) {
          found = gp.prop_id;
          if (out_val) {
            *out_val = prop_vals[i];
          }
          break;
        }
      }
    }
  }

  free(prop_ids);
  free(prop_vals);
  return found;
}

static void drm_fourcc_to_offsets(uint32_t fourcc, int * r, int * g, int * b, int * a, uint32_t * bpp) {
  switch (fourcc) {
    case AROMA_DRM_FORMAT_XBGR8888:
    case AROMA_DRM_FORMAT_ABGR8888:
      *r = 0; *g = 8; *b = 16; *a = 24; *bpp = 32;
      break;
    case AROMA_DRM_FORMAT_RGBX8888:
    case AROMA_DRM_FORMAT_RGBA8888:
      *r = 24; *g = 16; *b = 8; *a = 0; *bpp = 32;
      break;
    case AROMA_DRM_FORMAT_BGRX8888:
    case AROMA_DRM_FORMAT_BGRA8888:
      *r = 8; *g = 16; *b = 24; *a = 0; *bpp = 32;
      break;
    case AROMA_DRM_FORMAT_RGB565:
      *r = 11; *g = 5; *b = 0; *a = 0; *bpp = 16;
      break;
    case AROMA_DRM_FORMAT_XRGB8888:
    case AROMA_DRM_FORMAT_ARGB8888:
    default:
      *r = 16; *g = 8; *b = 0; *a = 24; *bpp = 32;
      break;
  }
}

static void drm_destroy_buffer(int fd, AROMA_DRM_BUFFER * buf) {
  if (!buf) {
    return;
  }
  if (buf->map != NULL && buf->map != MAP_FAILED) {
    munmap(buf->map, (size_t) buf->size);
    buf->map = NULL;
  }
  if (buf->fb_id != 0) {
    unsigned int fb_id = buf->fb_id;
    drm_ioctl_retry(fd, AROMA_DRM_IOCTL_MODE_RMFB, &fb_id);
    buf->fb_id = 0;
  }
  if (buf->handle != 0) {
    struct aroma_drm_mode_destroy_dumb dreq;
    memset(&dreq, 0, sizeof(dreq));
    dreq.handle = buf->handle;
    drm_ioctl_retry(fd, AROMA_DRM_IOCTL_MODE_DESTROY_DUMB, &dreq);
    buf->handle = 0;
  }
  buf->pitch = 0;
  buf->size  = 0;
}

static int drm_create_buffer(int fd, uint32_t width, uint32_t height,
                             uint32_t * io_fourcc, AROMA_DRM_BUFFER * buf) {
  static const uint32_t candidate_formats[] = {
    AROMA_DRM_FORMAT_XRGB8888,
    AROMA_DRM_FORMAT_ARGB8888,
    AROMA_DRM_FORMAT_XBGR8888,
    AROMA_DRM_FORMAT_ABGR8888,
    AROMA_DRM_FORMAT_RGBX8888,
    AROMA_DRM_FORMAT_RGBA8888,
    AROMA_DRM_FORMAT_RGB565
  };

  size_t num_candidates = sizeof(candidate_formats) / sizeof(candidate_formats[0]);
  size_t start_idx = 0;
  size_t end_idx   = num_candidates;

  /* If caller already picked a fourcc (for second buffer), stick to it */
  uint32_t forced_list[1];
  const uint32_t * formats = candidate_formats;
  if (*io_fourcc != 0) {
    forced_list[0] = *io_fourcc;
    formats        = forced_list;
    end_idx        = 1;
  }

  size_t i;
  for (i = start_idx; i < end_idx; i++) {
    uint32_t fmt = formats[i];
    uint32_t bpp = (fmt == AROMA_DRM_FORMAT_RGB565) ? 16 : 32;
    uint32_t depth = (fmt == AROMA_DRM_FORMAT_RGB565) ? 16 : 24;

    memset(buf, 0, sizeof(*buf));

    struct aroma_drm_mode_create_dumb creq;
    memset(&creq, 0, sizeof(creq));
    creq.width  = width;
    creq.height = height;
    creq.bpp    = bpp;
    if (drm_ioctl_retry(fd, AROMA_DRM_IOCTL_MODE_CREATE_DUMB, &creq) != 0) {
      continue;
    }

    buf->handle = creq.handle;
    buf->pitch  = creq.pitch;
    buf->size   = creq.size;

    /* Try ADDFB2 first (standard for modern kernels and fourcc formats) */
    struct aroma_drm_mode_fb_cmd2 fb2;
    memset(&fb2, 0, sizeof(fb2));
    fb2.width        = width;
    fb2.height       = height;
    fb2.pixel_format = fmt;
    fb2.handles[0]   = buf->handle;
    fb2.pitches[0]   = buf->pitch;
    fb2.offsets[0]   = 0;

    int fb_ok = (drm_ioctl_retry(fd, AROMA_DRM_IOCTL_MODE_ADDFB2, &fb2) == 0);
    if (fb_ok) {
      buf->fb_id = fb2.fb_id;
    } else if (fmt == AROMA_DRM_FORMAT_XRGB8888 || fmt == AROMA_DRM_FORMAT_RGB565) {
      /* Fallback to legacy ADDFB */
      struct aroma_drm_mode_fb_cmd fb1;
      memset(&fb1, 0, sizeof(fb1));
      fb1.width  = width;
      fb1.height = height;
      fb1.pitch  = buf->pitch;
      fb1.bpp    = bpp;
      fb1.depth  = depth;
      fb1.handle = buf->handle;
      if (drm_ioctl_retry(fd, AROMA_DRM_IOCTL_MODE_ADDFB, &fb1) == 0) {
        buf->fb_id = fb1.fb_id;
        fb_ok = 1;
      }
    }

    if (!fb_ok) {
      drm_destroy_buffer(fd, buf);
      continue;
    }

    struct aroma_drm_mode_map_dumb mreq;
    memset(&mreq, 0, sizeof(mreq));
    mreq.handle = buf->handle;
    if (drm_ioctl_retry(fd, AROMA_DRM_IOCTL_MODE_MAP_DUMB, &mreq) != 0) {
      drm_destroy_buffer(fd, buf);
      continue;
    }

    void * map = mmap(NULL, (size_t) buf->size, PROT_READ | PROT_WRITE,
                      MAP_SHARED, fd, (off_t) mreq.offset);
    if (map == MAP_FAILED) {
      drm_destroy_buffer(fd, buf);
      continue;
    }

    buf->map = (uint8_t *) map;
    memset(buf->map, 0, (size_t) buf->size);
    *io_fourcc = fmt;
    return 1;
  }

  return 0;
}

static int drm_connector_priority(uint32_t conn_type) {
  switch (conn_type) {
    case AROMA_DRM_MODE_CONNECTOR_DSI:  return 4;
    case AROMA_DRM_MODE_CONNECTOR_eDP:  return 3;
    case AROMA_DRM_MODE_CONNECTOR_LVDS: return 2;
    case AROMA_DRM_MODE_CONNECTOR_DPI:  return 2;
    default:                            return 1;
  }
}

static int drm_setup_atomic_props(AROMA_DRM_CTX * ctx, uint32_t crtc_index) {
  if (drm_set_client_cap(ctx->fd, AROMA_DRM_CLIENT_CAP_UNIVERSAL_PLANES, 1) != 0) {
    return 0;
  }
  if (drm_set_client_cap(ctx->fd, AROMA_DRM_CLIENT_CAP_ATOMIC, 1) != 0) {
    return 0;
  }

  struct aroma_drm_mode_get_plane_res pres;
  memset(&pres, 0, sizeof(pres));
  if (drm_ioctl_retry(ctx->fd, AROMA_DRM_IOCTL_MODE_GETPLANERES, &pres) != 0 ||
      pres.count_planes == 0) {
    return 0;
  }

  uint32_t * plane_ids = (uint32_t *) calloc(pres.count_planes, sizeof(uint32_t));
  if (!plane_ids) {
    return 0;
  }
  pres.plane_id_ptr = (uint64_t)(uintptr_t) plane_ids;
  if (drm_ioctl_retry(ctx->fd, AROMA_DRM_IOCTL_MODE_GETPLANERES, &pres) != 0) {
    free(plane_ids);
    return 0;
  }

  uint32_t chosen_plane = 0;
  uint32_t i;
  for (i = 0; i < pres.count_planes; i++) {
    struct aroma_drm_mode_get_plane pl;
    memset(&pl, 0, sizeof(pl));
    pl.plane_id = plane_ids[i];
    if (drm_ioctl_retry(ctx->fd, AROMA_DRM_IOCTL_MODE_GETPLANE, &pl) != 0) {
      continue;
    }
    if ((pl.possible_crtcs & (1U << crtc_index)) == 0) {
      continue;
    }
    uint64_t ptype = 0;
    if (drm_find_prop(ctx->fd, pl.plane_id, AROMA_DRM_MODE_OBJECT_PLANE, "type", &ptype) != 0 &&
        ptype == AROMA_DRM_PLANE_TYPE_PRIMARY) {
      chosen_plane = pl.plane_id;
      break;
    }
  }
  free(plane_ids);

  if (chosen_plane == 0) {
    return 0;
  }

  ctx->plane_id          = chosen_plane;
  ctx->prop_conn_crtc_id = drm_find_prop(ctx->fd, ctx->conn_id, AROMA_DRM_MODE_OBJECT_CONNECTOR, "CRTC_ID", NULL);
  ctx->prop_crtc_active  = drm_find_prop(ctx->fd, ctx->crtc_id, AROMA_DRM_MODE_OBJECT_CRTC, "ACTIVE", NULL);
  ctx->prop_crtc_mode_id = drm_find_prop(ctx->fd, ctx->crtc_id, AROMA_DRM_MODE_OBJECT_CRTC, "MODE_ID", NULL);
  ctx->prop_plane_fb_id  = drm_find_prop(ctx->fd, ctx->plane_id, AROMA_DRM_MODE_OBJECT_PLANE, "FB_ID", NULL);
  ctx->prop_plane_crtc_id = drm_find_prop(ctx->fd, ctx->plane_id, AROMA_DRM_MODE_OBJECT_PLANE, "CRTC_ID", NULL);
  ctx->prop_plane_src_x  = drm_find_prop(ctx->fd, ctx->plane_id, AROMA_DRM_MODE_OBJECT_PLANE, "SRC_X", NULL);
  ctx->prop_plane_src_y  = drm_find_prop(ctx->fd, ctx->plane_id, AROMA_DRM_MODE_OBJECT_PLANE, "SRC_Y", NULL);
  ctx->prop_plane_src_w  = drm_find_prop(ctx->fd, ctx->plane_id, AROMA_DRM_MODE_OBJECT_PLANE, "SRC_W", NULL);
  ctx->prop_plane_src_h  = drm_find_prop(ctx->fd, ctx->plane_id, AROMA_DRM_MODE_OBJECT_PLANE, "SRC_H", NULL);
  ctx->prop_plane_crtc_x = drm_find_prop(ctx->fd, ctx->plane_id, AROMA_DRM_MODE_OBJECT_PLANE, "CRTC_X", NULL);
  ctx->prop_plane_crtc_y = drm_find_prop(ctx->fd, ctx->plane_id, AROMA_DRM_MODE_OBJECT_PLANE, "CRTC_Y", NULL);
  ctx->prop_plane_crtc_w = drm_find_prop(ctx->fd, ctx->plane_id, AROMA_DRM_MODE_OBJECT_PLANE, "CRTC_W", NULL);
  ctx->prop_plane_crtc_h = drm_find_prop(ctx->fd, ctx->plane_id, AROMA_DRM_MODE_OBJECT_PLANE, "CRTC_H", NULL);

  if (!ctx->prop_conn_crtc_id || !ctx->prop_crtc_active || !ctx->prop_crtc_mode_id ||
      !ctx->prop_plane_fb_id || !ctx->prop_plane_crtc_id ||
      !ctx->prop_plane_src_w || !ctx->prop_plane_src_h ||
      !ctx->prop_plane_crtc_w || !ctx->prop_plane_crtc_h) {
    return 0;
  }

  struct aroma_drm_mode_create_blob blob;
  memset(&blob, 0, sizeof(blob));
  blob.data   = (uint64_t)(uintptr_t) ctx->mode_raw;
  blob.length = sizeof(struct aroma_drm_mode_modeinfo);
  if (drm_ioctl_retry(ctx->fd, AROMA_DRM_IOCTL_MODE_CREATEPROPBLOB, &blob) != 0 ||
      blob.blob_id == 0) {
    return 0;
  }

  ctx->mode_blob_id = blob.blob_id;
  return 1;
}

static int drm_atomic_commit(AROMA_DRM_CTX * ctx, uint32_t fb_id, int allow_modeset) {
  uint32_t objs[3];
  uint32_t count_props[3];
  uint32_t props[16];
  uint64_t values[16];
  uint32_t n_objs  = 0;
  uint32_t n_props = 0;

  if (allow_modeset) {
    /* Connector */
    objs[n_objs]        = ctx->conn_id;
    count_props[n_objs] = 1;
    props[n_props]      = ctx->prop_conn_crtc_id;
    values[n_props]     = ctx->crtc_id;
    n_props++;
    n_objs++;

    /* CRTC */
    objs[n_objs]        = ctx->crtc_id;
    count_props[n_objs] = 2;
    props[n_props]      = ctx->prop_crtc_active;
    values[n_props]     = 1;
    n_props++;
    props[n_props]      = ctx->prop_crtc_mode_id;
    values[n_props]     = ctx->mode_blob_id;
    n_props++;
    n_objs++;
  }

  /* Primary Plane */
  uint32_t plane_prop_start = n_props;
  objs[n_objs] = ctx->plane_id;

  props[n_props] = ctx->prop_plane_fb_id;   values[n_props] = fb_id; n_props++;
  props[n_props] = ctx->prop_plane_crtc_id; values[n_props] = ctx->crtc_id; n_props++;

  if (allow_modeset) {
    if (ctx->prop_plane_src_x) { props[n_props] = ctx->prop_plane_src_x; values[n_props] = 0; n_props++; }
    if (ctx->prop_plane_src_y) { props[n_props] = ctx->prop_plane_src_y; values[n_props] = 0; n_props++; }
    props[n_props] = ctx->prop_plane_src_w;  values[n_props] = ((uint64_t) ctx->width) << 16;  n_props++;
    props[n_props] = ctx->prop_plane_src_h;  values[n_props] = ((uint64_t) ctx->height) << 16; n_props++;
    if (ctx->prop_plane_crtc_x) { props[n_props] = ctx->prop_plane_crtc_x; values[n_props] = 0; n_props++; }
    if (ctx->prop_plane_crtc_y) { props[n_props] = ctx->prop_plane_crtc_y; values[n_props] = 0; n_props++; }
    props[n_props] = ctx->prop_plane_crtc_w; values[n_props] = ctx->width;  n_props++;
    props[n_props] = ctx->prop_plane_crtc_h; values[n_props] = ctx->height; n_props++;
  }

  count_props[n_objs] = n_props - plane_prop_start;
  n_objs++;

  struct aroma_drm_mode_atomic atomic;
  memset(&atomic, 0, sizeof(atomic));
  atomic.flags           = allow_modeset ? AROMA_DRM_MODE_ATOMIC_ALLOW_MODESET : 0;
  atomic.count_objs      = n_objs;
  atomic.objs_ptr        = (uint64_t)(uintptr_t) objs;
  atomic.count_props_ptr = (uint64_t)(uintptr_t) count_props;
  atomic.props_ptr       = (uint64_t)(uintptr_t) props;
  atomic.prop_values_ptr = (uint64_t)(uintptr_t) values;

  return (drm_ioctl_retry(ctx->fd, AROMA_DRM_IOCTL_MODE_ATOMIC, &atomic) == 0) ? 1 : 0;
}

static int drm_legacy_setcrtc(AROMA_DRM_CTX * ctx, uint32_t fb_id) {
  struct aroma_drm_mode_crtc crtc;
  memset(&crtc, 0, sizeof(crtc));
  crtc.crtc_id            = ctx->crtc_id;
  crtc.fb_id              = fb_id;
  crtc.set_connectors_ptr = (uint64_t)(uintptr_t) &ctx->conn_id;
  crtc.count_connectors   = 1;
  crtc.mode_valid         = 1;
  memcpy(&crtc.mode, ctx->mode_raw, sizeof(struct aroma_drm_mode_modeinfo));
  return (drm_ioctl_retry(ctx->fd, AROMA_DRM_IOCTL_MODE_SETCRTC, &crtc) == 0) ? 1 : 0;
}

static void drm_mark_dirty(AROMA_DRM_CTX * ctx, uint32_t fb_id) {
  struct aroma_drm_clip_rect clip;
  clip.x1 = 0;
  clip.y1 = 0;
  clip.x2 = (unsigned short) ctx->width;
  clip.y2 = (unsigned short) ctx->height;

  struct aroma_drm_mode_fb_dirty_cmd dirty;
  memset(&dirty, 0, sizeof(dirty));
  dirty.fb_id     = fb_id;
  dirty.num_clips = 1;
  dirty.clips_ptr = (uint64_t)(uintptr_t) &clip;
  drm_ioctl_retry(ctx->fd, AROMA_DRM_IOCTL_MODE_DIRTYFB, &dirty);
}

static int drm_try_card(AROMA_DRM_CTX * ctx, const char * devpath) {
  int fd = open(devpath, O_RDWR | O_CLOEXEC);
  if (fd < 0) {
    return 0;
  }

  /* Attempt to acquire DRM master (ignore error if already master) */
  int is_master = 0;
  if (drm_ioctl_retry(fd, AROMA_DRM_IOCTL_SET_MASTER, NULL) == 0) {
    is_master = 1;
  }

  struct aroma_drm_mode_card_res res;
  memset(&res, 0, sizeof(res));
  if (drm_ioctl_retry(fd, AROMA_DRM_IOCTL_MODE_GETRESOURCES, &res) != 0 ||
      res.count_connectors == 0 || res.count_crtcs == 0) {
    if (is_master) drm_ioctl_retry(fd, AROMA_DRM_IOCTL_DROP_MASTER, NULL);
    close(fd);
    return 0;
  }

  uint32_t * conn_ids = (uint32_t *) calloc(res.count_connectors, sizeof(uint32_t));
  uint32_t * crtc_ids = (uint32_t *) calloc(res.count_crtcs, sizeof(uint32_t));
  uint32_t * enc_ids  = (uint32_t *) calloc(res.count_encoders ? res.count_encoders : 1, sizeof(uint32_t));
  uint32_t * fb_ids   = (uint32_t *) calloc(res.count_fbs ? res.count_fbs : 1, sizeof(uint32_t));

  if (!conn_ids || !crtc_ids || !enc_ids || !fb_ids) {
    free(conn_ids); free(crtc_ids); free(enc_ids); free(fb_ids);
    if (is_master) drm_ioctl_retry(fd, AROMA_DRM_IOCTL_DROP_MASTER, NULL);
    close(fd);
    return 0;
  }

  res.connector_id_ptr = (uint64_t)(uintptr_t) conn_ids;
  res.crtc_id_ptr      = (uint64_t)(uintptr_t) crtc_ids;
  res.encoder_id_ptr   = (uint64_t)(uintptr_t) enc_ids;
  res.fb_id_ptr        = (uint64_t)(uintptr_t) fb_ids;

  if (drm_ioctl_retry(fd, AROMA_DRM_IOCTL_MODE_GETRESOURCES, &res) != 0) {
    free(conn_ids); free(crtc_ids); free(enc_ids); free(fb_ids);
    if (is_master) drm_ioctl_retry(fd, AROMA_DRM_IOCTL_DROP_MASTER, NULL);
    close(fd);
    return 0;
  }

  /* Find best connected connector with valid modes and CRTC */
  int      best_prio     = -1;
  uint32_t best_conn_id  = 0;
  uint32_t best_crtc_id  = 0;
  uint32_t best_crtc_idx = 0;
  struct aroma_drm_mode_modeinfo best_mode;
  memset(&best_mode, 0, sizeof(best_mode));

  uint32_t c;
  for (c = 0; c < res.count_connectors; c++) {
    struct aroma_drm_mode_get_connector conn;
    memset(&conn, 0, sizeof(conn));
    conn.connector_id = conn_ids[c];
    if (drm_ioctl_retry(fd, AROMA_DRM_IOCTL_MODE_GETCONNECTOR, &conn) != 0) {
      continue;
    }
    if (conn.connection != AROMA_DRM_MODE_CONNECTED || conn.count_modes == 0) {
      continue;
    }

    int prio = drm_connector_priority(conn.connector_type);
    if (prio <= best_prio) {
      continue;
    }

    struct aroma_drm_mode_modeinfo * modes =
      (struct aroma_drm_mode_modeinfo *) calloc(conn.count_modes, sizeof(struct aroma_drm_mode_modeinfo));
    uint32_t * c_encs  = (uint32_t *) calloc(conn.count_encoders ? conn.count_encoders : 1, sizeof(uint32_t));
    uint32_t * c_props = (uint32_t *) calloc(conn.count_props ? conn.count_props : 1, sizeof(uint32_t));
    uint64_t * c_pvals = (uint64_t *) calloc(conn.count_props ? conn.count_props : 1, sizeof(uint64_t));

    if (!modes || !c_encs || !c_props || !c_pvals) {
      free(modes); free(c_encs); free(c_props); free(c_pvals);
      continue;
    }

    conn.modes_ptr       = (uint64_t)(uintptr_t) modes;
    conn.encoders_ptr    = (uint64_t)(uintptr_t) c_encs;
    conn.props_ptr       = (uint64_t)(uintptr_t) c_props;
    conn.prop_values_ptr = (uint64_t)(uintptr_t) c_pvals;

    if (drm_ioctl_retry(fd, AROMA_DRM_IOCTL_MODE_GETCONNECTOR, &conn) != 0 ||
        conn.count_modes == 0) {
      free(modes); free(c_encs); free(c_props); free(c_pvals);
      continue;
    }

    /* Resolve CRTC */
    uint32_t crtc_id = 0;
    uint32_t crtc_idx = 0;

    if (conn.encoder_id != 0) {
      struct aroma_drm_mode_get_encoder enc;
      memset(&enc, 0, sizeof(enc));
      enc.encoder_id = conn.encoder_id;
      if (drm_ioctl_retry(fd, AROMA_DRM_IOCTL_MODE_GETENCODER, &enc) == 0 && enc.crtc_id != 0) {
        uint32_t k;
        for (k = 0; k < res.count_crtcs; k++) {
          if (crtc_ids[k] == enc.crtc_id) {
            crtc_id  = enc.crtc_id;
            crtc_idx = k;
            break;
          }
        }
      }
    }

    if (crtc_id == 0) {
      uint32_t e;
      for (e = 0; e < conn.count_encoders && crtc_id == 0; e++) {
        struct aroma_drm_mode_get_encoder enc;
        memset(&enc, 0, sizeof(enc));
        enc.encoder_id = c_encs[e];
        if (drm_ioctl_retry(fd, AROMA_DRM_IOCTL_MODE_GETENCODER, &enc) != 0) {
          continue;
        }
        uint32_t k;
        for (k = 0; k < res.count_crtcs; k++) {
          if (enc.possible_crtcs & (1U << k)) {
            crtc_id  = crtc_ids[k];
            crtc_idx = k;
            break;
          }
        }
      }
    }

    if (crtc_id != 0) {
      /* Choose preferred mode, or first mode */
      uint32_t m_idx = 0;
      uint32_t m;
      for (m = 0; m < conn.count_modes; m++) {
        if (modes[m].type & AROMA_DRM_MODE_TYPE_PREFERRED) {
          m_idx = m;
          break;
        }
      }
      best_prio     = prio;
      best_conn_id  = conn.connector_id;
      best_crtc_id  = crtc_id;
      best_crtc_idx = crtc_idx;
      best_mode     = modes[m_idx];
    }

    free(modes); free(c_encs); free(c_props); free(c_pvals);
  }

  free(conn_ids); free(crtc_ids); free(enc_ids); free(fb_ids);

  if (best_conn_id == 0 || best_crtc_id == 0 || best_mode.hdisplay == 0 || best_mode.vdisplay == 0) {
    if (is_master) drm_ioctl_retry(fd, AROMA_DRM_IOCTL_DROP_MASTER, NULL);
    close(fd);
    return 0;
  }

  memset(ctx, 0, sizeof(*ctx));
  ctx->fd        = fd;
  ctx->is_master = is_master;
  ctx->conn_id   = best_conn_id;
  ctx->crtc_id   = best_crtc_id;
  ctx->width     = best_mode.hdisplay;
  ctx->height    = best_mode.vdisplay;
  memcpy(ctx->mode_raw, &best_mode, sizeof(best_mode));

  /* Save current CRTC state to restore on exit */
  struct aroma_drm_mode_crtc saved_crtc;
  memset(&saved_crtc, 0, sizeof(saved_crtc));
  saved_crtc.crtc_id = ctx->crtc_id;
  if (drm_ioctl_retry(ctx->fd, AROMA_DRM_IOCTL_MODE_GETCRTC, &saved_crtc) == 0) {
    ctx->saved_crtc_fb_id = saved_crtc.fb_id;
    ctx->has_saved_crtc   = 1;
    memcpy(ctx->saved_crtc_raw, &saved_crtc, sizeof(saved_crtc));
  }

  /* Setup Atomic KMS properties once before trying candidate pixel formats */
  int atomic_ready = drm_setup_atomic_props(ctx, best_crtc_idx);

  /*
   * Try candidate pixel formats in order so Qualcomm/MediaTek/Exynos/Tensor
   * Android 9-17 primary planes that reject XRGB8888 still succeed with
   * XBGR8888 / ABGR8888 / ARGB8888 / RGB565.
   */
  static const uint32_t modeset_formats[] = {
    AROMA_DRM_FORMAT_XRGB8888,
    AROMA_DRM_FORMAT_XBGR8888,
    AROMA_DRM_FORMAT_ARGB8888,
    AROMA_DRM_FORMAT_ABGR8888,
    AROMA_DRM_FORMAT_RGBX8888,
    AROMA_DRM_FORMAT_RGBA8888,
    AROMA_DRM_FORMAT_RGB565
  };

  size_t fi;
  for (fi = 0; fi < sizeof(modeset_formats) / sizeof(modeset_formats[0]); fi++) {
    uint32_t fourcc = modeset_formats[fi];
    if (!drm_create_buffer(ctx->fd, ctx->width, ctx->height, &fourcc, &ctx->bufs[0])) {
      continue;
    }

    int committed = 0;
    if (atomic_ready && drm_atomic_commit(ctx, ctx->bufs[0].fb_id, 1)) {
      ctx->use_atomic   = 1;
      ctx->modeset_done = 1;
      committed         = 1;
    } else if (drm_legacy_setcrtc(ctx, ctx->bufs[0].fb_id)) {
      ctx->use_atomic   = 0;
      ctx->modeset_done = 1;
      committed         = 1;
    }

    if (!committed) {
      drm_destroy_buffer(ctx->fd, &ctx->bufs[0]);
      continue;
    }

    ctx->num_bufs = 1;
    ctx->fourcc   = fourcc;
    ctx->pitch    = ctx->bufs[0].pitch;
    drm_fourcc_to_offsets(fourcc, &ctx->r_offset, &ctx->g_offset, &ctx->b_offset, &ctx->a_offset, &ctx->bpp);

    if (drm_create_buffer(ctx->fd, ctx->width, ctx->height, &fourcc, &ctx->bufs[1])) {
      ctx->num_bufs = 2;
    }
    ctx->front_buf = 0;
    return 1;
  }

  /* Could not take display (e.g. parent holds DRM master or driver rejected modeset) */
  aroma_drm_close(ctx);
  return 0;
}

/* ================= Public API ================= */

int aroma_drm_init(AROMA_DRM_CTX * ctx) {
  if (!ctx) {
    return 0;
  }
  memset(ctx, 0, sizeof(*ctx));
  ctx->fd = -1;

  char path[32];
  int i;
  for (i = 0; i < 8; i++) {
    snprintf(path, sizeof(path), "/dev/dri/card%d", i);
    if (access(path, R_OK | W_OK) != 0) {
      continue;
    }
    if (drm_try_card(ctx, path)) {
      return 1;
    }
  }

  return 0;
}

uint8_t * aroma_drm_backbuffer(AROMA_DRM_CTX * ctx) {
  if (!ctx || ctx->fd < 0 || ctx->num_bufs <= 0) {
    return NULL;
  }
  int idx = (ctx->num_bufs > 1) ? (ctx->front_buf ^ 1) : 0;
  return ctx->bufs[idx].map;
}

int aroma_drm_flip(AROMA_DRM_CTX * ctx) {
  if (!ctx || ctx->fd < 0 || ctx->num_bufs <= 0) {
    return 0;
  }

  int next_idx = (ctx->num_bufs > 1) ? (ctx->front_buf ^ 1) : 0;
  uint32_t fb_id = ctx->bufs[next_idx].fb_id;
  int ok = 0;

  if (ctx->use_atomic) {
    ok = drm_atomic_commit(ctx, fb_id, 0);
    if (!ok) {
      ok = drm_atomic_commit(ctx, fb_id, 1);
    }
  }

  if (!ok) {
    if (ctx->num_bufs > 1) {
      struct aroma_drm_mode_crtc_page_flip pf;
      memset(&pf, 0, sizeof(pf));
      pf.crtc_id = ctx->crtc_id;
      pf.fb_id   = fb_id;
      if (drm_ioctl_retry(ctx->fd, AROMA_DRM_IOCTL_MODE_PAGE_FLIP, &pf) == 0) {
        ok = 1;
      }
    }
    if (!ok) {
      ok = drm_legacy_setcrtc(ctx, fb_id);
    }
  }

  /* Flush command-mode DSI panels that rely on DIRTYFB */
  drm_mark_dirty(ctx, fb_id);

  if (ok) {
    ctx->front_buf = next_idx;
  }
  return ok;
}

void aroma_drm_close(AROMA_DRM_CTX * ctx) {
  if (!ctx || ctx->fd < 0) {
    return;
  }

  /* Best-effort restore of previous recovery CRTC framebuffer */
  if (ctx->modeset_done && ctx->has_saved_crtc && ctx->saved_crtc_fb_id != 0) {
    struct aroma_drm_mode_crtc saved_crtc;
    memcpy(&saved_crtc, ctx->saved_crtc_raw, sizeof(saved_crtc));
    saved_crtc.set_connectors_ptr = (uint64_t)(uintptr_t) &ctx->conn_id;
    saved_crtc.count_connectors   = 1;
    drm_ioctl_retry(ctx->fd, AROMA_DRM_IOCTL_MODE_SETCRTC, &saved_crtc);
  }

  if (ctx->mode_blob_id != 0) {
    struct aroma_drm_mode_destroy_blob dblob;
    memset(&dblob, 0, sizeof(dblob));
    dblob.blob_id = ctx->mode_blob_id;
    drm_ioctl_retry(ctx->fd, AROMA_DRM_IOCTL_MODE_DESTROYPROPBLOB, &dblob);
    ctx->mode_blob_id = 0;
  }

  int i;
  for (i = 0; i < 2; i++) {
    drm_destroy_buffer(ctx->fd, &ctx->bufs[i]);
  }

  if (ctx->is_master) {
    drm_ioctl_retry(ctx->fd, AROMA_DRM_IOCTL_DROP_MASTER, NULL);
    ctx->is_master = 0;
  }

  close(ctx->fd);
  ctx->fd = -1;
}
