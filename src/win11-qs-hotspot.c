/*
 * Windows 11-style Mobile hotspot tile backed by libnm / nmcli.
 * GPL-2.0-or-later.
 */

#include "config.h"

#include <string.h>
#include <glib/gi18n-lib.h>
#include <NetworkManager.h>

#include "shopno-qs-features.h"
#include "shopno-qs-tile.h"

typedef struct
{
  GtkWidget    *tile;
  NMClient     *client;
  GCancellable *cancellable;
  gchar        *wifi_iface;
  gboolean      ap_supported;
  gboolean      checked_ap;
  gboolean      torn_down;
} HotspotFeature;

static gboolean
is_ap_connection (NMConnection *conn)
{
  NMSettingWireless *s_wifi;

  if (conn == NULL)
    return FALSE;

  s_wifi = nm_connection_get_setting_wireless (conn);
  if (s_wifi == NULL)
    return FALSE;

  return g_strcmp0 (nm_setting_wireless_get_mode (s_wifi), "ap") == 0;
}

static NMDevice *
find_wifi_device (NMClient *client)
{
  const GPtrArray *devs = nm_client_get_devices (client);

  if (devs == NULL)
    return NULL;

  for (guint i = 0; i < devs->len; i++)
    {
      NMDevice *dev = g_ptr_array_index (devs, i);
      if (NM_IS_DEVICE_WIFI (dev))
        return dev;
    }

  return NULL;
}

static NMActiveConnection *
find_active_ap (NMClient *client)
{
  const GPtrArray *acs = nm_client_get_active_connections (client);

  if (acs == NULL)
    return NULL;

  for (guint i = 0; i < acs->len; i++)
    {
      NMActiveConnection *ac = g_ptr_array_index (acs, i);
      NMRemoteConnection *rc = nm_active_connection_get_connection (ac);
      if (rc != NULL && is_ap_connection (NM_CONNECTION (rc)))
        return ac;
    }

  return NULL;
}

static NMConnection *
find_saved_ap (NMClient *client)
{
  const GPtrArray *conns = nm_client_get_connections (client);

  if (conns == NULL)
    return NULL;

  for (guint i = 0; i < conns->len; i++)
    {
      NMConnection *conn = NM_CONNECTION (g_ptr_array_index (conns, i));
      if (is_ap_connection (conn))
        return conn;
    }

  return NULL;
}

static void
hotspot_update (HotspotFeature *self)
{
  NMActiveConnection *active;

  if (self->torn_down || self->tile == NULL)
    return;

  if (self->client == NULL || self->wifi_iface == NULL || !self->ap_supported)
    {
      shopno_qs_tile_set_available (SHOPNO_QS_TILE (self->tile), FALSE,
                                    self->checked_ap ? _("Wi-Fi adapter does not support hotspot mode")
                                                     : _("Checking hotspot support…"));
      return;
    }

  shopno_qs_tile_set_available (SHOPNO_QS_TILE (self->tile), TRUE, NULL);
  active = find_active_ap (self->client);
  shopno_qs_tile_set_active (SHOPNO_QS_TILE (self->tile), active != NULL);
}

static void
on_ap_probe_done (GObject      *source,
                  GAsyncResult *res,
                  gpointer      user_data)
{
  HotspotFeature *self = user_data;
  GError         *error = NULL;
  gchar          *out = NULL;

  if (!g_subprocess_communicate_utf8_finish (G_SUBPROCESS (source), res, &out, NULL, &error))
    {
      if (error != NULL && g_error_matches (error, G_IO_ERROR, G_IO_ERROR_CANCELLED))
        {
          g_error_free (error);
          return;
        }
      g_clear_error (&error);
    }

  self->checked_ap = TRUE;
  self->ap_supported = (out != NULL && strstr (out, "yes") != NULL);
  g_free (out);
  hotspot_update (self);
}

static void
probe_ap_support (HotspotFeature *self)
{
  GSubprocess *proc;
  GError      *error = NULL;

  if (self->wifi_iface == NULL || self->torn_down)
    {
      self->checked_ap = TRUE;
      self->ap_supported = FALSE;
      hotspot_update (self);
      return;
    }

  proc = g_subprocess_new (G_SUBPROCESS_FLAGS_STDOUT_PIPE | G_SUBPROCESS_FLAGS_STDERR_SILENCE,
                           &error,
                           "nmcli", "-t", "-f", "WIFI-PROPERTIES.AP", "device", "show", self->wifi_iface,
                           NULL);
  if (proc == NULL)
    {
      g_clear_error (&error);
      self->checked_ap = TRUE;
      self->ap_supported = FALSE;
      hotspot_update (self);
      return;
    }

  g_subprocess_communicate_utf8_async (proc, NULL, self->cancellable, on_ap_probe_done, self);
  g_object_unref (proc);
}

static void
on_hotspot_nm_activate_done (GObject      *source,
                             GAsyncResult *res,
                             gpointer      user_data)
{
  NMActiveConnection *ac;
  GError             *error = NULL;

  ac = nm_client_activate_connection_finish (NM_CLIENT (source), res, &error);
  if (error != NULL)
    {
      if (!g_error_matches (error, G_IO_ERROR, G_IO_ERROR_CANCELLED))
        g_warning ("Hotspot activate failed: %s", error->message);
      g_error_free (error);
      return;
    }
  g_clear_object (&ac);
}

static void
on_hotspot_nm_deactivate_done (GObject      *source,
                               GAsyncResult *res,
                               gpointer      user_data)
{
  GError *error = NULL;

  if (!nm_client_deactivate_connection_finish (NM_CLIENT (source), res, &error))
    {
      if (error != NULL && !g_error_matches (error, G_IO_ERROR, G_IO_ERROR_CANCELLED))
        g_warning ("Hotspot deactivate failed: %s", error->message);
      g_clear_error (&error);
    }
}

static void
on_hotspot_clicked (HotspotFeature *self)
{
  NMActiveConnection *active;
  NMConnection       *saved;
  NMDevice           *dev;

  if (self->client == NULL || !self->ap_supported || self->wifi_iface == NULL || self->torn_down)
    return;

  active = find_active_ap (self->client);
  if (active != NULL)
    {
      nm_client_deactivate_connection_async (self->client, active, self->cancellable,
                                             on_hotspot_nm_deactivate_done, NULL);
      return;
    }

  saved = find_saved_ap (self->client);
  dev = find_wifi_device (self->client);
  if (saved != NULL && dev != NULL)
    {
      nm_client_activate_connection_async (self->client, saved, dev, NULL,
                                           self->cancellable, on_hotspot_nm_activate_done, NULL);
      return;
    }

  {
    gchar  *argv[] = { "nmcli", "device", "wifi", "hotspot", "ifname", self->wifi_iface, NULL };
    GError *error = NULL;
    if (!g_spawn_async (NULL, argv, NULL, G_SPAWN_SEARCH_PATH, NULL, NULL, NULL, &error))
      g_clear_error (&error);
  }
}

static void
on_hotspot_client_ready (GObject      *source,
                         GAsyncResult *res,
                         gpointer      user_data)
{
  HotspotFeature *self = user_data;
  GError         *error = NULL;
  NMClient       *client;
  NMDevice       *dev;

  client = nm_client_new_finish (res, &error);
  if (error != NULL)
    {
      if (!g_error_matches (error, G_IO_ERROR, G_IO_ERROR_CANCELLED) && !self->torn_down && self->tile != NULL)
        shopno_qs_tile_set_available (SHOPNO_QS_TILE (self->tile), FALSE, error->message);
      g_error_free (error);
      return;
    }

  self->client = client;
  dev = find_wifi_device (client);
  if (dev != NULL)
    self->wifi_iface = g_strdup (nm_device_get_iface (dev));

  g_signal_connect_swapped (client, "active-connection-added", G_CALLBACK (hotspot_update), self);
  g_signal_connect_swapped (client, "active-connection-removed", G_CALLBACK (hotspot_update), self);
  g_signal_connect_swapped (client, "notify::active-connections", G_CALLBACK (hotspot_update), self);

  probe_ap_support (self);
}

static void
hotspot_teardown (HotspotFeature *self)
{
  if (self->torn_down)
    return;
  self->torn_down = TRUE;

  if (self->cancellable != NULL)
    {
      g_cancellable_cancel (self->cancellable);
      g_clear_object (&self->cancellable);
    }
  if (self->client != NULL)
    {
      g_signal_handlers_disconnect_by_data (self->client, self);
      g_clear_object (&self->client);
    }
  self->tile = NULL;
}

static void
hotspot_free (gpointer data)
{
  HotspotFeature *self = data;
  hotspot_teardown (self);
  g_free (self->wifi_iface);
  g_free (self);
}

void
win11_qs_hotspot_attach (ShopnoQsWindow *window)
{
  HotspotFeature *self = g_new0 (HotspotFeature, 1);

  self->cancellable = g_cancellable_new ();
  g_object_set_data_full (G_OBJECT (window), "win11-qs-hotspot", self, hotspot_free);

  self->tile = shopno_qs_tile_new ("network-wireless-hotspot-symbolic", _("Mobile hotspot"), FALSE);
  g_signal_connect_swapped (self->tile, "destroy", G_CALLBACK (hotspot_teardown), self);
  g_signal_connect_swapped (self->tile, "toggled", G_CALLBACK (on_hotspot_clicked), self);
  shopno_qs_window_add_tile (window, WIN11_QS_TILE_HOTSPOT, self->tile);

  nm_client_new_async (self->cancellable, on_hotspot_client_ready, self);
}
