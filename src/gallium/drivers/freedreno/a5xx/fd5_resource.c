/*
 * Copyright © 2018 Rob Clark <robclark@freedesktop.org>
 * SPDX-License-Identifier: MIT
 *
 * Authors:
 *    Rob Clark <robclark@freedesktop.org>
 */

#include "fd5_resource.h"
#include "fd5_blitter.h"
#include "fd5_format.h"
#include "drm-uapi/drm_fourcc.h"

static void
setup_lrz(struct fd_resource *rsc)
{
   struct fd_screen *screen = fd_screen(rsc->b.b.screen);
   fdl5_lrz_layout_init(&rsc->lrz_layout, rsc->b.b.width0, rsc->b.b.height0,
                        rsc->b.b.nr_samples);
   rsc->lrz = fd_bo_new(screen->dev, rsc->lrz_layout.lrz_total_size,
                        FD_BO_NOMAP, "lrz");
}

static bool
ok_ubwc_format(enum pipe_format format)
{
   switch (format) {
   case PIPE_FORMAT_R8G8B8A8_UNORM:
   case PIPE_FORMAT_R8G8B8X8_UNORM:
   case PIPE_FORMAT_B8G8R8A8_UNORM:
   case PIPE_FORMAT_B8G8R8X8_UNORM:
   case PIPE_FORMAT_R8G8B8A8_SRGB:
   case PIPE_FORMAT_R8G8B8X8_SRGB:
   case PIPE_FORMAT_B8G8R8A8_SRGB:
   case PIPE_FORMAT_B8G8R8X8_SRGB:
      return true;
   default:
      return false;
   }
}

bool
fd5_can_ubwc(const struct pipe_resource *prsc)
{
   if (FD_DBG(NOUBWC))
      return false;
   if (prsc->target != PIPE_TEXTURE_2D && prsc->target != PIPE_TEXTURE_RECT)
      return false;
   if (prsc->last_level || prsc->array_size > 1 || prsc->depth0 > 1 ||
       prsc->nr_samples > 1)
      return false;
   if (prsc->bind & (PIPE_BIND_SHADER_IMAGE | PIPE_BIND_LINEAR))
      return false;
   return ok_ubwc_format(prsc->format);
}

uint32_t
fd5_layout_resource(struct fd_resource *rsc, enum fd_layout_type type)
{
   struct pipe_resource *prsc = &rsc->b.b;
   bool ubwc = false;
   unsigned tile_mode = 0;

   if (FD_DBG(LRZ) && has_depth(prsc->format) && !is_z32(prsc->format))
      setup_lrz(rsc);

   if (type == FD_LAYOUT_UBWC && fd5_can_ubwc(prsc))
      ubwc = true;
   if (ubwc || (type == FD_LAYOUT_TILED && FD_DBG(TTILE)))
      tile_mode = fd5_tile_mode(prsc);

   struct fdl_image_params params = fd_image_params(prsc, ubwc, tile_mode, 0);

   fdl5_layout_image(&rsc->layout, &params);

   return rsc->layout.size;
}

static bool
fd5_layout_resource_for_handle(struct fd_resource *rsc,
                               struct winsys_handle *handle)
{
   struct pipe_resource *prsc = &rsc->b.b;

   if (handle->modifier != DRM_FORMAT_MOD_QCOM_COMPRESSED)
      return fd_layout_resource_for_handle(rsc, handle);

   if (!fd5_can_ubwc(prsc) || handle->offset != 0)
      return false;

   struct fdl_image_params params = fd_image_params(prsc, true, TILE5_3, 0);

   fdl5_layout_image(&rsc->layout, &params);

   return handle->stride == fd_resource_pitch(rsc, 0);
}

static bool
fd5_is_format_supported(struct pipe_screen *pscreen, enum pipe_format fmt,
                        uint64_t modifier)
{
   switch (modifier) {
   case DRM_FORMAT_MOD_LINEAR:
      return true;
   case DRM_FORMAT_MOD_QCOM_COMPRESSED:
      return !FD_DBG(NOUBWC) && ok_ubwc_format(fmt);
   default:
      return false;
   }
}

void
fd5_resource_screen_init(struct pipe_screen *pscreen)
{
   struct fd_screen *screen = fd_screen(pscreen);

   screen->layout_resource = fd5_layout_resource;
   screen->layout_resource_for_handle = fd5_layout_resource_for_handle;
   screen->is_format_supported = fd5_is_format_supported;
   screen->tile_mode = fd5_tile_mode;
}
