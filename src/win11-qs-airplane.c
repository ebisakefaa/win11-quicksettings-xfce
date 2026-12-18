/*
 * Windows 11-style Airplane mode tile coordinating NetworkManager and BlueZ.
 * Remembers prior Wi-Fi and Bluetooth states and restores them on exit.
 * GPL-2.0-or-later.
 */

#include "config.h"

#include <glib/gi18n-lib.h>

#include "shopno-qs-bluetooth.h"
#include "shopno-qs-features.h"
#include "shopno-qs-network.h"
#include "shopno-qs-tile.h"

typedef struct
{
  ShopnoQsNetwork   *network;
  ShopnoQsBluetooth *bluetooth;
  GtkWidget         *tile;
  gboolean           active;
  gboolean           saved_wifi;
  gboolean           saved_bt;
  gboolean           torn_down;
} AirplaneFeature;

static void
airplane_update (AirplaneFeature *self)
{
  gboolean wifi_avail;
  gboolean bt_avail;
  gboolean wifi_on;
  gboolean bt_on;

  if (self->torn_down || self->tile == NULL)
    return;

  wifi_avail = shopno_qs_network_get_wifi_available (self->network);
  bt_avail = shopno_qs_bluetooth_get_available (self->bluetooth);
  wifi_on = wifi_avail && shopno_qs_network_get_wifi_enabled (self->network);
  bt_on = bt_avail && shopno_qs_bluetooth_get_powered (self->bluetooth);

  if (!wifi_avail && !bt_avail)
    {
      self->active = FALSE;
      shopno_qs_tile_set_available (SHOPNO_QS_TILE (self->tile), FALSE, _("No wireless radios detected"));
      return;
    }

  shopno_qs_tile_set_available (SHOPNO_QS_TILE (self->tile), TRUE, NULL);

  /* Turning any radio back on manually clears Airplane mode */
  if (self->active && (wifi_on || bt_on))
    self->active = FALSE;

  shopno_qs_tile_set_active (SHOPNO_QS_TILE (self->tile), self->active);
  shopno_qs_tile_set_icon_name (SHOPNO_QS_TILE (self->tile), "airplane-mode-symbolic");
}

static void
airplane_clicked (AirplaneFeature *self)
{
  gboolean wifi_avail = shopno_qs_network_get_wifi_available (self->network);
  gboolean bt_avail = shopno_qs_bluetooth_get_available (self->bluetooth);

  if (!self->active)
    {
      self->saved_wifi = wifi_avail && shopno_qs_network_get_wifi_enabled (self->network);
      self->saved_bt = bt_avail && shopno_qs_bluetooth_get_powered (self->bluetooth);
      self->active = TRUE;

      if (wifi_avail)
        shopno_qs_network_set_wifi_enabled (self->network, FALSE);
      if (bt_avail)
        shopno_qs_bluetooth_set_powered (self->bluetooth, FALSE);
    }
  else
    {
      self->active = FALSE;
      if (wifi_avail && (self->saved_wifi || !self->saved_bt))
        shopno_qs_network_set_wifi_enabled (self->network, TRUE);
      if (bt_avail && self->saved_bt)
        shopno_qs_bluetooth_set_powered (self->bluetooth, TRUE);
    }

  airplane_update (self);
}

static void
airplane_teardown (AirplaneFeature *self)
{
  if (self->torn_down)
    return;
  self->torn_down = TRUE;

  if (self->network != NULL)
    {
      g_signal_handlers_disconnect_by_data (self->network, self);
      g_clear_object (&self->network);
    }
  if (self->bluetooth != NULL)
    {
      g_signal_handlers_disconnect_by_data (self->bluetooth, self);
      g_clear_object (&self->bluetooth);
    }
  self->tile = NULL;
}

static void
airplane_free (gpointer data)
{
  AirplaneFeature *self = data;
  airplane_teardown (self);
  g_free (self);
}

void
win11_qs_airplane_attach (ShopnoQsWindow *window)
{
  AirplaneFeature *self = g_new0 (AirplaneFeature, 1);

  self->network = shopno_qs_network_get_default ();
  self->bluetooth = shopno_qs_bluetooth_get_default ();
  g_object_set_data_full (G_OBJECT (window), "win11-qs-airplane", self, airplane_free);

  self->tile = shopno_qs_tile_new ("airplane-mode-symbolic", _("Airplane mode"), FALSE);
  g_signal_connect_swapped (self->tile, "destroy", G_CALLBACK (airplane_teardown), self);
  g_signal_connect_swapped (self->tile, "clicked", G_CALLBACK (airplane_clicked), self);
  shopno_qs_window_add_tile (window, WIN11_QS_TILE_AIRPLANE, self->tile);

  g_signal_connect_swapped (self->network, "changed", G_CALLBACK (airplane_update), self);
  g_signal_connect_swapped (self->bluetooth, "changed", G_CALLBACK (airplane_update), self);
  airplane_update (self);
}
