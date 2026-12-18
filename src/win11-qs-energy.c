/*
 * Windows 11-style Energy saver tile backed by power-profiles-daemon over D-Bus.
 * Supports both net.hadess.PowerProfiles and org.freedesktop.UPower.PowerProfiles.
 * GPL-2.0-or-later.
 */

#include "config.h"

#include <glib/gi18n-lib.h>

#include "shopno-qs-features.h"
#include "shopno-qs-tile.h"

typedef struct
{
  GtkWidget       *tile;
  GDBusConnection *bus;
  GCancellable    *cancellable;
  const gchar     *bus_name;
  const gchar     *obj_path;
  guint            sub_id;
  gboolean         tried_fallback;
  gboolean         saver_active;
  gboolean         available;
  gboolean         torn_down;
} EnergyFeature;

static void energy_fetch_profile (EnergyFeature *self);

static void
energy_apply_profile (EnergyFeature *self,
                      const gchar   *profile)
{
  if (self->torn_down || self->tile == NULL)
    return;

  self->available = TRUE;
  self->saver_active = (g_strcmp0 (profile, "power-saver") == 0);
  shopno_qs_tile_set_available (SHOPNO_QS_TILE (self->tile), TRUE, NULL);
  shopno_qs_tile_set_active (SHOPNO_QS_TILE (self->tile), self->saver_active);
}

static void
on_props_changed (GDBusConnection *conn,
                  const gchar     *sender_name,
                  const gchar     *object_path,
                  const gchar     *interface_name,
                  const gchar     *signal_name,
                  GVariant        *parameters,
                  gpointer         user_data)
{
  EnergyFeature *self = user_data;
  GVariant      *changed = NULL;
  gchar         *profile = NULL;

  if (self->torn_down || parameters == NULL)
    return;

  g_variant_get (parameters, "(s@a{sv}as)", NULL, &changed, NULL);
  if (changed != NULL)
    {
      if (g_variant_lookup (changed, "ActiveProfile", "s", &profile))
        {
          energy_apply_profile (self, profile);
          g_free (profile);
        }
      g_variant_unref (changed);
    }
}

static void
energy_subscribe (EnergyFeature *self)
{
  if (self->sub_id != 0)
    {
      g_dbus_connection_signal_unsubscribe (self->bus, self->sub_id);
      self->sub_id = 0;
    }

  self->sub_id = g_dbus_connection_signal_subscribe (self->bus,
                                                       self->bus_name,
                                                       "org.freedesktop.DBus.Properties",
                                                       "PropertiesChanged",
                                                       self->obj_path,
                                                       NULL,
                                                       G_DBUS_SIGNAL_FLAGS_NONE,
                                                       on_props_changed,
                                                       self,
                                                       NULL);
}

static void
on_get_profile_done (GObject      *source,
                     GAsyncResult *res,
                     gpointer      user_data)
{
  EnergyFeature *self = user_data;
  GError        *error = NULL;
  GVariant      *ret;
  GVariant      *val = NULL;

  ret = g_dbus_connection_call_finish (G_DBUS_CONNECTION (source), res, &error);
  if (error != NULL)
    {
      if (g_error_matches (error, G_IO_ERROR, G_IO_ERROR_CANCELLED))
        {
          g_error_free (error);
          return;
        }
      g_error_free (error);

      if (!self->tried_fallback)
        {
          self->tried_fallback = TRUE;
          self->bus_name = "net.hadess.PowerProfiles";
          self->obj_path = "/net/hadess/PowerProfiles";
          energy_subscribe (self);
          energy_fetch_profile (self);
          return;
        }

      self->available = FALSE;
      if (!self->torn_down && self->tile != NULL)
        shopno_qs_tile_set_available (SHOPNO_QS_TILE (self->tile), FALSE,
                                      _("power-profiles-daemon is not available"));
      return;
    }

  g_variant_get (ret, "(v)", &val);
  if (val != NULL && g_variant_is_of_type (val, G_VARIANT_TYPE_STRING))
    energy_apply_profile (self, g_variant_get_string (val, NULL));
  if (val != NULL)
    g_variant_unref (val);
  g_variant_unref (ret);
}

static void
energy_fetch_profile (EnergyFeature *self)
{
  if (self->bus == NULL || self->torn_down)
    return;

  g_dbus_connection_call (self->bus,
                          self->bus_name,
                          self->obj_path,
                          "org.freedesktop.DBus.Properties",
                          "Get",
                          g_variant_new ("(ss)", self->bus_name, "ActiveProfile"),
                          G_VARIANT_TYPE ("(v)"),
                          G_DBUS_CALL_FLAGS_NONE,
                          -1,
                          self->cancellable,
                          on_get_profile_done,
                          self);
}

static void
on_set_profile_done (GObject      *source,
                     GAsyncResult *res,
                     gpointer      user_data)
{
  GError   *error = NULL;
  GVariant *ret;

  ret = g_dbus_connection_call_finish (G_DBUS_CONNECTION (source), res, &error);
  if (error != NULL)
    {
      if (!g_error_matches (error, G_IO_ERROR, G_IO_ERROR_CANCELLED))
        g_warning ("Energy saver toggle failed: %s", error->message);
      g_error_free (error);
      return;
    }
  g_variant_unref (ret);
}

static void
energy_clicked (EnergyFeature *self)
{
  const gchar *target;

  if (!self->available || self->bus == NULL || self->torn_down)
    return;

  target = self->saver_active ? "balanced" : "power-saver";
  g_dbus_connection_call (self->bus,
                          self->bus_name,
                          self->obj_path,
                          "org.freedesktop.DBus.Properties",
                          "Set",
                          g_variant_new ("(ssv)", self->bus_name, "ActiveProfile",
                                         g_variant_new_string (target)),
                          NULL,
                          G_DBUS_CALL_FLAGS_NONE,
                          -1,
                          self->cancellable,
                          on_set_profile_done,
                          NULL);
}

static void
on_bus_ready (GObject      *source,
              GAsyncResult *res,
              gpointer      user_data)
{
  EnergyFeature   *self = user_data;
  GError          *error = NULL;
  GDBusConnection *bus;

  bus = g_bus_get_finish (res, &error);
  if (error != NULL)
    {
      if (!g_error_matches (error, G_IO_ERROR, G_IO_ERROR_CANCELLED) && !self->torn_down && self->tile != NULL)
        shopno_qs_tile_set_available (SHOPNO_QS_TILE (self->tile), FALSE, error->message);
      g_error_free (error);
      return;
    }

  self->bus = bus;
  energy_subscribe (self);
  energy_fetch_profile (self);
}

static void
energy_teardown (EnergyFeature *self)
{
  if (self->torn_down)
    return;
  self->torn_down = TRUE;

  if (self->cancellable != NULL)
    {
      g_cancellable_cancel (self->cancellable);
      g_clear_object (&self->cancellable);
    }
  if (self->bus != NULL && self->sub_id != 0)
    {
      g_dbus_connection_signal_unsubscribe (self->bus, self->sub_id);
      self->sub_id = 0;
    }
  g_clear_object (&self->bus);
  self->tile = NULL;
}

static void
energy_free (gpointer data)
{
  EnergyFeature *self = data;
  energy_teardown (self);
  g_free (self);
}

void
win11_qs_energy_attach (ShopnoQsWindow *window)
{
  EnergyFeature *self = g_new0 (EnergyFeature, 1);

  self->bus_name = "org.freedesktop.UPower.PowerProfiles";
  self->obj_path = "/org/freedesktop/UPower/PowerProfiles";
  self->cancellable = g_cancellable_new ();
  g_object_set_data_full (G_OBJECT (window), "win11-qs-energy", self, energy_free);

  self->tile = shopno_qs_tile_new ("battery-leaf-symbolic", _("Energy saver"), FALSE);
  if (!gtk_icon_theme_has_icon (gtk_icon_theme_get_default (), "battery-leaf-symbolic"))
    shopno_qs_tile_set_icon_name (SHOPNO_QS_TILE (self->tile), "power-profile-power-saver-symbolic");

  g_signal_connect_swapped (self->tile, "destroy", G_CALLBACK (energy_teardown), self);
  g_signal_connect_swapped (self->tile, "toggled", G_CALLBACK (energy_clicked), self);
  shopno_qs_window_add_tile (window, WIN11_QS_TILE_ENERGY, self->tile);

  g_bus_get (G_BUS_TYPE_SYSTEM, self->cancellable, on_bus_ready, self);
}
