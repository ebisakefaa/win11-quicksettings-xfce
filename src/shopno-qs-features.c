/*
 * Attaches all Win11 24H2 Quick Settings features in default page order.
 * GPL-2.0-or-later.
 */

#include "config.h"

#include "shopno-qs-features.h"

void
shopno_qs_features_attach (ShopnoQsWindow *window)
{
  /* Page 1 (default 3x2 viewport) */
  shopno_qs_wifi_attach (window);
  shopno_qs_bluetooth_attach (window);
  win11_qs_vpn_attach (window);
  win11_qs_airplane_attach (window);
  win11_qs_energy_attach (window);
  shopno_qs_night_light_attach (window);

  /* Page 2 (revealed by scrolling / pagination rail) */
  win11_qs_accessibility_attach (window);
  win11_qs_hotspot_attach (window);
  win11_qs_nearby_attach (window);
  win11_qs_cast_attach (window);
  win11_qs_project_attach (window);
  win11_qs_captions_attach (window);

  /* Page 3 (hardware-dependent and optional tiles) */
  win11_qs_rotation_attach (window);
  shopno_qs_dnd_attach (window);
  win11_qs_studio_attach (window);
  shopno_qs_ethernet_attach (window);

  /* Sliders (24H2 order: Brightness top, Volume bottom) */
  shopno_qs_brightness_attach (window);
  shopno_qs_volume_attach (window);

  /* Dynamic media bar & footer */
  win11_qs_mpris_attach (window);
  shopno_qs_footer_attach (window);
}
