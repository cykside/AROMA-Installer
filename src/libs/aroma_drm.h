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
 * Supports modern Android 10-17 Recovery (GKI 5.x/6.x kernels, Legacy + Atomic KMS)
 */

#ifndef __AROMA_DRM_H__
#define __AROMA_DRM_H__

#include <stdint.h>
#include <stddef.h>

typedef struct {
  uint32_t fb_id;
  uint32_t handle;
  uint32_t pitch;
  uint64_t size;
  uint8_t * map;
} AROMA_DRM_BUFFER;

typedef struct {
  int              fd;
  int              is_master;
  int              use_atomic;
  uint32_t         width;
  uint32_t         height;
  uint32_t         pitch;
  uint32_t         bpp;
  uint32_t         fourcc;
  int              r_offset;
  int              g_offset;
  int              b_offset;
  int              a_offset;

  uint32_t         conn_id;
  uint32_t         crtc_id;
  uint32_t         plane_id;
  uint32_t         mode_blob_id;
  uint32_t         saved_crtc_fb_id;
  int              has_saved_crtc;
  int              modeset_done;

  /* Atomic property IDs */
  uint32_t         prop_conn_crtc_id;
  uint32_t         prop_crtc_active;
  uint32_t         prop_crtc_mode_id;
  uint32_t         prop_plane_fb_id;
  uint32_t         prop_plane_crtc_id;
  uint32_t         prop_plane_src_x;
  uint32_t         prop_plane_src_y;
  uint32_t         prop_plane_src_w;
  uint32_t         prop_plane_src_h;
  uint32_t         prop_plane_crtc_x;
  uint32_t         prop_plane_crtc_y;
  uint32_t         prop_plane_crtc_w;
  uint32_t         prop_plane_crtc_h;

  /* Double-buffered dumb buffers */
  AROMA_DRM_BUFFER bufs[2];
  int              front_buf;
  int              num_bufs;

  /* Saved mode info (opaque 68-byte drm_mode_modeinfo) */
  uint8_t          mode_raw[68];
  uint8_t          saved_crtc_raw[104];
} AROMA_DRM_CTX;

/* Initialize DRM/KMS display. Returns 1 on success, 0 on failure. */
int aroma_drm_init(AROMA_DRM_CTX * ctx);

/* Get pointer to the current backbuffer to draw into. */
uint8_t * aroma_drm_backbuffer(AROMA_DRM_CTX * ctx);

/* Present the backbuffer to the display (atomic commit or legacy setcrtc/pageflip/dirtyfb). */
int aroma_drm_flip(AROMA_DRM_CTX * ctx);

/* Release DRM/KMS resources and restore previous CRTC state if possible. */
void aroma_drm_close(AROMA_DRM_CTX * ctx);

#endif /* __AROMA_DRM_H__ */
