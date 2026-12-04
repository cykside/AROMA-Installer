/*
 * Copyright (C) 2011-2013 Ahmad Amarullah ( http://amarullz.com/ )
 * Copyright (C) 2026 AROMA Installer Contributors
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
 * UNIVERSAL DEVICE - TRANSLATOR FOR TOUCH DEVICE
 *   Supports Linux Multi-Touch Protocol B (Android 10-17), Protocol A, and Single-Touch
 *   Prefix : INDR_
 *
 */
#ifndef __AROMA_CORE_UNIVERSAL_INPUT_DRIVER_TRANSLATE_TOUCH__
#define __AROMA_CORE_UNIVERSAL_INPUT_DRIVER_TRANSLATE_TOUCH__

#include <stdint.h>

/*
 * Defines
 *
 */
#define ABS_MT_POSITION   0x2a
#ifndef ABS_MT_SLOT
#define ABS_MT_SLOT       0x2f
#endif

/*
 * Function : Calculate touch event with calibration data (64-bit overflow-safe)
 *            Maps raw touch coordinates into physical display coordinates.
 */
static byte INDR_calibrate(AINPUTP me, INDR_POSP p, int * x, int * y) {
  /* Determine physical display dimensions from logical screen + rotation */
  INDR_INTERNALP mi = (INDR_INTERNALP) me->internal;
  int phys_w = (me->screen_rotation == 90 || me->screen_rotation == 270)
               ? me->screen_height : me->screen_width;
  int phys_h = (me->screen_rotation == 90 || me->screen_rotation == 270)
               ? me->screen_width : me->screen_height;
  int fb_width  = phys_w;
  int fb_height = phys_h;

  if (mi->touch_swap_xy) {
    fb_width  = phys_h;
    fb_height = phys_w;
  }

  /* No Need Calculating Calibration */
  if (p->xi.minimum == p->xi.maximum || p->yi.minimum == p->yi.maximum) {
    *x = p->x;
    *y = p->y;
    if (*x < 0) *x = 0;
    if (*y < 0) *y = 0;
    if (fb_width > 0 && *x >= fb_width) *x = fb_width - 1;
    if (fb_height > 0 && *y >= fb_height) *y = fb_height - 1;
    return 1;
  }

  /* 64-bit safe calculation for high-resolution Android touch controllers */
  int64_t x_range = (int64_t) p->xi.maximum - (int64_t) p->xi.minimum;
  int64_t y_range = (int64_t) p->yi.maximum - (int64_t) p->yi.minimum;
  if (x_range <= 0 || y_range <= 0 || fb_width <= 0 || fb_height <= 0) {
    return 0;
  }

  int64_t cx = ((int64_t) p->x - (int64_t) p->xi.minimum) * (int64_t)(fb_width - 1) / x_range;
  int64_t cy = ((int64_t) p->y - (int64_t) p->yi.minimum) * (int64_t)(fb_height - 1) / y_range;

  if (cx < 0) cx = 0;
  if (cy < 0) cy = 0;
  if (cx >= fb_width)  cx = fb_width - 1;
  if (cy >= fb_height) cy = fb_height - 1;

  *x = (int) cx;
  *y = (int) cy;
  return 1;
}

/*
 * Function : Translate RAW Multitouch / Single-Touch Device
 *
 */
byte INDR_translate_touch(AINPUTP me, INDR_DEVICEP dev,
                          AINPUT_EVENTP dest_ev, struct input_event * ev) {
  /* Get Internal Data */
  INDR_INTERNALP mi = (INDR_INTERNALP) me->internal;

  /* Process BTN_TOUCH Key Event (used by single-touch and many MT Protocol B drivers) */
  if (ev->type == EV_KEY && ev->code == BTN_TOUCH) {
    if (ev->value == 0) {
      dev->p.state            |= INDR_POS_ST_RLS_NEXT;
      dev->p.release_next_syn  = 1;
    }
    else {
      dev->p.mt_tracking_up    = 0;
      dev->p.release_next_syn  = 0;
      dev->p.state            &= ~INDR_POS_ST_RLS_NEXT;
    }
    goto return_none;
  }

  /* Process EV_ABS Event */
  if (ev->type == EV_ABS) {
    switch (ev->code) {
      case ABS_MT_SLOT:
        /* Multi-Touch Protocol B slot selection */
        dev->p.mt_slot = ev->value;
        goto return_none;

      case ABS_X:
        /* Single-Touch X */
        dev->p.state |= INDR_POS_ST_SYNC_X | INDR_POS_ST_HAS_X;
        dev->p.x      = ev->value;
        break;

      case ABS_Y:
        /* Single-Touch Y */
        dev->p.state |= INDR_POS_ST_SYNC_Y | INDR_POS_ST_HAS_Y;
        dev->p.y      = ev->value;
        break;

      case ABS_MT_POSITION_X:
        /* Only track primary slot (slot 0) */
        if (dev->p.mt_slot != 0) {
          goto return_none;
        }
        dev->p.state |= INDR_POS_ST_SYNC_X | INDR_POS_ST_HAS_X;
        dev->p.x      = ev->value;
        break;

      case ABS_MT_POSITION_Y:
        /* Only track primary slot (slot 0) */
        if (dev->p.mt_slot != 0) {
          goto return_none;
        }
        dev->p.state |= INDR_POS_ST_SYNC_Y | INDR_POS_ST_HAS_Y;
        dev->p.y      = ev->value;
        break;

      case ABS_MT_POSITION:
        /* Legacy combined Multitouch XY Event */
        dev->p.state |= INDR_POS_ST_SYNC_X | INDR_POS_ST_SYNC_Y |
                        INDR_POS_ST_HAS_X | INDR_POS_ST_HAS_Y;
        if (ev->value == (int)(1U << 31)) {
          dev->p.state |= INDR_POS_ST_LASTSYNC | INDR_POS_ST_RLS_NEXT;
          dev->p.x = 0;
          dev->p.y = 0;
        }
        else {
          dev->p.state &= ~INDR_POS_ST_LASTSYNC;
          dev->p.x = (ev->value & 0x7FFF0000) >> 16;
          dev->p.y = (ev->value & 0xFFFF);
        }
        ev->type = EV_SYN;
        ev->code = SYN_REPORT;
        break;

      case ABS_MT_TOUCH_MAJOR:
      case ABS_MT_PRESSURE:
        if (dev->p.mt_slot != 0) {
          goto return_none;
        }
        /* Legacy Protocol A release on 0 pressure/major (skip if Protocol B tracking is active) */
        if (ev->value == 0 && !dev->p.mt_tracking_up) {
          dev->p.state |= INDR_POS_ST_RLS_NEXT;
        }
        break;

      case ABS_MT_TRACKING_ID:
        if (dev->p.mt_slot != 0) {
          goto return_none;
        }
        if (ev->value < 0) {
          /* Finger lifted on slot 0 (Protocol B) */
          dev->p.state            |= INDR_POS_ST_RLS_NEXT;
          dev->p.release_next_syn  = 1;
          dev->p.mt_tracking_up    = 1;
        }
        else {
          /* New finger contact on slot 0 */
          dev->p.mt_tracking_up    = 0;
          dev->p.release_next_syn  = 0;
          dev->p.state            &= ~INDR_POS_ST_RLS_NEXT;
        }
        break;

      default:
        goto return_none;
    }
  }

  /* Process EV_SYN Event */
  if (ev->type == EV_SYN) {
    if (ev->code == SYN_MT_REPORT) {
      /* Return on SYN_MT_REPORT */
      goto return_none;
    }
    else if (ev->code != SYN_REPORT) {
      /* Return and clear syn on non SYN_REPORT */
      goto return_clear_sync;
    }

    if ((dev->p.state & INDR_POS_ST_RLS_NEXT) ||
        (dev->p.release_next_syn) ||
        ((dev->p.state & INDR_POS_ST_LASTSYNC) &&
         !(dev->p.state & (INDR_POS_ST_SYNC_X | INDR_POS_ST_SYNC_Y)) &&
         !dev->p.mt_tracking_up &&
         !(dev->p.state & INDR_POS_ST_DOWNED))) {
      dev->p.release_next_syn = 0;
      dest_ev->x = dev->p.tx;
      dest_ev->y = dev->p.ty;

      /* Ignore duplicate UP events when not pressed */
      if ((dev->p.tx == -1) || (dev->p.ty == -1)) {
        dev->p.state &= ~(INDR_POS_ST_DOWNED | INDR_POS_ST_RLS_NEXT |
                          INDR_POS_ST_SYNC_X | INDR_POS_ST_SYNC_Y);
        goto return_clear_sync;
      }

      /* Reset Translated Coordinate */
      dev->p.tx     = -1;
      dev->p.ty     = -1;
      dev->p.state &= ~(INDR_POS_ST_DOWNED | INDR_POS_ST_RLS_NEXT |
                        INDR_POS_ST_SYNC_X | INDR_POS_ST_SYNC_Y |
                        INDR_POS_ST_HAS_X  | INDR_POS_ST_HAS_Y);

      /* It was touch up event if not on virtualkey */
      if (!(dev->p.state & INDR_POS_ST_IS_VKEY)) {
        dest_ev->type  = AINPUT_EV_TYPE_TOUCH;
        dest_ev->state = AINPUT_EV_STATE_UP;
        dest_ev->key   = 0;
      }
      else {
        dev->p.state &= ~INDR_POS_ST_IS_VKEY;
        struct input_event key_ev;
        memset(&key_ev, 0, sizeof(key_ev));
        key_ev.type  = EV_KEY;
        key_ev.code  = dev->vks[dev->p.vk].scan;
        key_ev.value = 3; /* Cancel by default */

        int xd = abs(dev->vks[dev->p.vk].x - dest_ev->x);
        int yd = abs(dev->vks[dev->p.vk].y - dest_ev->y);
        if ((xd < dev->vks[dev->p.vk].w / 2) && (yd < dev->vks[dev->p.vk].h / 2)) {
          key_ev.value = 0; /* Virtual key UP */
        }

        dev->p.vk = -1;
        return INDR_translate_keyboard(me, dev, dest_ev, &key_ev);
      }

      return AINPUT_EV_RET_TOUCH;
    }

    /* Set on EV_SYN */
    dev->p.state |= INDR_POS_ST_LASTSYNC;

    /* Check if we have valid X & Y and at least one axis updated */
    int has_update = (dev->p.state & (INDR_POS_ST_SYNC_X | INDR_POS_ST_SYNC_Y)) != 0;
    int has_both   = ((dev->p.state & INDR_POS_ST_HAS_X) && (dev->p.state & INDR_POS_ST_HAS_Y));
    if (!has_update || !has_both) {
      goto return_none;
    }

    int cx = -1;
    int cy = -1;
    if (!INDR_calibrate(me, &dev->p, &cx, &cy)) {
      goto return_none;
    }

    /* Physical Swap & Flip Handler */
    {
      int phys_w = (me->screen_rotation == 90 || me->screen_rotation == 270)
                   ? me->screen_height : me->screen_width;
      int phys_h = (me->screen_rotation == 90 || me->screen_rotation == 270)
                   ? me->screen_width : me->screen_height;
      if (mi->touch_swap_xy) {
        int tmp = cx;
        cx = cy;
        cy = tmp;
      }
      if (mi->touch_flip_x) {
        cx = phys_w - 1 - cx;
      }
      if (mi->touch_flip_y) {
        cy = phys_h - 1 - cy;
      }

      /* Apply inverse display rotation */
      if (me->screen_rotation == 90) {
        int lx = cy;
        int ly = phys_w - 1 - cx;
        cx = lx;
        cy = ly;
      }
      else if (me->screen_rotation == 180) {
        cx = phys_w - 1 - cx;
        cy = phys_h - 1 - cy;
      }
      else if (me->screen_rotation == 270) {
        int lx = phys_h - 1 - cy;
        int ly = cx;
        cx = lx;
        cy = ly;
      }
    }

    if (cx < 0 || cy < 0) {
      goto return_none;
    }

    /* Reset per-frame axis dirty flags (retain HAS_X/HAS_Y for Protocol B single-axis moves) */
    dev->p.state &= ~(INDR_POS_ST_SYNC_X | INDR_POS_ST_SYNC_Y);

    /* On first touch */
    if (!(dev->p.state & INDR_POS_ST_DOWNED)) {
      dev->p.state |= INDR_POS_ST_DOWNED;

      /* Attempt mapping to virtual key */
      int i;
      for (i = 0; i < dev->vkn; i++) {
        int xd = abs(dev->vks[i].x - cx);
        int yd = abs(dev->vks[i].y - cy);
        if ((xd < dev->vks[i].w / 2) && (yd < dev->vks[i].h / 2)) {
          dev->p.state |= INDR_POS_ST_IS_VKEY;
          dev->p.vk     = i;
          dev->p.tx     = cx;
          dev->p.ty     = cy;
          struct input_event key_ev;
          memset(&key_ev, 0, sizeof(key_ev));
          key_ev.type  = EV_KEY;
          key_ev.code  = dev->vks[i].scan;
          key_ev.value = 1;
          return INDR_translate_keyboard(me, dev, dest_ev, &key_ev);
        }
      }

      dest_ev->state = AINPUT_EV_STATE_DOWN;
    }
    else {
      /* On Touch Move */
      if (dev->p.state & INDR_POS_ST_IS_VKEY) {
        dev->p.tx = cx;
        dev->p.ty = cy;
        goto return_none;
      }
      dest_ev->state = AINPUT_EV_STATE_MOVE;
    }

    dev->p.tx      = cx;
    dev->p.ty      = cy;
    dest_ev->type  = AINPUT_EV_TYPE_TOUCH;
    dest_ev->key   = 0;
    dest_ev->x     = dev->p.tx;
    dest_ev->y     = dev->p.ty;
    return AINPUT_EV_RET_TOUCH;
  }

return_clear_sync:
  dev->p.state &= ~INDR_POS_ST_LASTSYNC;
return_none:
  return AINPUT_EV_RET_NONE;
}

#endif // __AROMA_CORE_UNIVERSAL_INPUT_DRIVER_TRANSLATE_TOUCH__
