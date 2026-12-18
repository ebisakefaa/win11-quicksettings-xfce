/*
 * Copyright (C) 2026 FA Saikat
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 */

#ifndef __SHOPNO_QS_FEATURES_H__
#define __SHOPNO_QS_FEATURES_H__

#include "shopno-qs-window.h"

G_BEGIN_DECLS

/* Tile ids, stored in the hidden-tiles setting */
#define SHOPNO_QS_TILE_WIFI         "wifi"
#define SHOPNO_QS_TILE_ETHERNET     "ethernet"
#define SHOPNO_QS_TILE_BLUETOOTH    "bluetooth"
/* Do not disturb was called Focus assist; the id stays for saved settings */
#define SHOPNO_QS_TILE_DND          "focus-assist"
#define SHOPNO_QS_TILE_NIGHT_LIGHT  "night-light"
#define WIN11_QS_TILE_VPN           "vpn"
#define WIN11_QS_TILE_AIRPLANE      "airplane"
#define WIN11_QS_TILE_ENERGY        "energy-saver"
#define WIN11_QS_TILE_ACCESSIBILITY "accessibility"
#define WIN11_QS_TILE_HOTSPOT       "mobile-hotspot"
#define WIN11_QS_TILE_NEARBY        "nearby-sharing"
#define WIN11_QS_TILE_CAST          "cast"
#define WIN11_QS_TILE_PROJECT       "project"
#define WIN11_QS_TILE_CAPTIONS      "live-captions"
#define WIN11_QS_TILE_ROTATION      "rotation-lock"
#define WIN11_QS_TILE_STUDIO        "studio-effects"

/* Each feature adds its tiles, sliders, pages and footer items to the
 * window, and lives as long as the window */
void shopno_qs_wifi_attach      (ShopnoQsWindow *window);
void shopno_qs_ethernet_attach  (ShopnoQsWindow *window);
void shopno_qs_bluetooth_attach (ShopnoQsWindow *window);
void shopno_qs_dnd_attach       (ShopnoQsWindow *window);
void shopno_qs_night_light_attach (ShopnoQsWindow *window);
void shopno_qs_brightness_attach (ShopnoQsWindow *window);
void shopno_qs_volume_attach    (ShopnoQsWindow *window);
void shopno_qs_footer_attach        (ShopnoQsWindow *window);
void win11_qs_vpn_attach            (ShopnoQsWindow *window);
void win11_qs_airplane_attach       (ShopnoQsWindow *window);
void win11_qs_energy_attach         (ShopnoQsWindow *window);
void win11_qs_accessibility_attach  (ShopnoQsWindow *window);
void win11_qs_hotspot_attach        (ShopnoQsWindow *window);
void win11_qs_project_attach        (ShopnoQsWindow *window);
void win11_qs_nearby_attach         (ShopnoQsWindow *window);
void win11_qs_cast_attach           (ShopnoQsWindow *window);
void win11_qs_captions_attach       (ShopnoQsWindow *window);
void win11_qs_rotation_attach       (ShopnoQsWindow *window);
void win11_qs_studio_attach         (ShopnoQsWindow *window);
void win11_qs_mpris_attach          (ShopnoQsWindow *window);

/* Adds every feature, in the order they appear on Windows 11 */
void shopno_qs_features_attach (ShopnoQsWindow *window);

G_END_DECLS

#endif /* !__SHOPNO_QS_FEATURES_H__ */
