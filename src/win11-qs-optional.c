/*
 * Auto-detected Windows 11 Quick Settings tiles:
 * Nearby sharing, Cast, Live captions, Rotation lock, and Studio Effects.
 * Tiles cleanly disable themselves when their backend or hardware is absent.
 * GPL-2.0-or-later.
 */

#include "config.h"

#include <glib/gi18n-lib.h>

#include "shopno-qs-features.h"
#include "shopno-qs-tile.h"

static gchar *
find_first_program (const gchar * const *names)
{
  for (gint i = 0; names[i] != NULL; i++)
    {
      gchar *path = g_find_program_in_path (names[i]);
      if (path != NULL)
        return path;
      if (g_path_is_absolute (names[i]) && g_file_test (names[i], G_FILE_TEST_IS_EXECUTABLE))
        return g_strdup (names[i]);
    }
  return NULL;
}

static void
on_launch_program_clicked (GtkWidget *tile,
                           gpointer   user_data)
{
  const gchar *path = user_data;
  gchar       *argv[] = { (gchar *) path, NULL };
  GError      *error = NULL;

  if (path != NULL && !g_spawn_async (NULL, argv, NULL, G_SPAWN_DEFAULT, NULL, NULL, NULL, &error))
    g_clear_error (&error);
}

static void
attach_launcher_tile (ShopnoQsWindow      *window,
                      const gchar         *id,
                      const gchar         *icon_name,
                      const gchar         *label,
                      const gchar * const *candidates,
                      const gchar         *missing_reason)
{
  GtkWidget *tile = shopno_qs_tile_new (icon_name, label, FALSE);
  gchar     *path = find_first_program (candidates);

  if (path == NULL)
    {
      shopno_qs_tile_set_available (SHOPNO_QS_TILE (tile), FALSE, missing_reason);
    }
  else
    {
      g_object_set_data_full (G_OBJECT (tile), "qs-launch-path", path, g_free);
      g_signal_connect (tile, "toggled", G_CALLBACK (on_launch_program_clicked), path);
    }

  shopno_qs_window_add_tile (window, id, tile);
}

void
win11_qs_nearby_attach (ShopnoQsWindow *window)
{
  static const gchar * const cmds[] = { "kdeconnect-app", "localsend", "localsend_app", NULL };
  attach_launcher_tile (window,
                        WIN11_QS_TILE_NEARBY,
                        "emblem-shared-symbolic",
                        _("Nearby sharing"),
                        cmds,
                        _("Install KDE Connect or LocalSend to enable Nearby sharing"));
}

void
win11_qs_cast_attach (ShopnoQsWindow *window)
{
  static const gchar * const cmds[] = { "gnome-network-displays", NULL };
  attach_launcher_tile (window,
                        WIN11_QS_TILE_CAST,
                        "video-display-symbolic",
                        _("Cast"),
                        cmds,
                        _("Install gnome-network-displays to enable Cast"));
}

void
win11_qs_captions_attach (ShopnoQsWindow *window)
{
  gchar *user_flatpak = g_build_filename (g_get_home_dir (),
                                          ".local/share/flatpak/exports/bin/net.sapples.LiveCaptions",
                                          NULL);
  const gchar *cmds[] = {
    "livecaptions",
    "/var/lib/flatpak/exports/bin/net.sapples.LiveCaptions",
    user_flatpak,
    NULL
  };

  attach_launcher_tile (window,
                        WIN11_QS_TILE_CAPTIONS,
                        "media-view-subtitles-symbolic",
                        _("Live captions"),
                        cmds,
                        _("Install Live Captions (Flatpak) to enable"));
  g_free (user_flatpak);
}

void
win11_qs_studio_attach (ShopnoQsWindow *window)
{
  static const gchar * const cmds[] = { "obs", NULL };
  attach_launcher_tile (window,
                        WIN11_QS_TILE_STUDIO,
                        "camera-video-symbolic",
                        _("Studio Effects"),
                        cmds,
                        _("Requires OBS Studio and v4l2loopback virtual camera"));
}

/* Rotation lock: probes net.hadess.SensorProxy HasAccelerometer asynchronously */
typedef struct
{
  GtkWidget    *tile;
  GCancellable *cancellable;
  gboolean      has_accel;
  gboolean      locked;
  gboolean      torn_down;
} RotationFeature;

static void
on_rotation_clicked (RotationFeature *self)
{
  if (!self->has_accel || self->torn_down || self->tile == NULL)
    return;

  self->locked = !self->locked;
  shopno_qs_tile_set_active (SHOPNO_QS_TILE (self->tile), self->locked);
}

static void
on_accel_prop_done (GObject      *source,
                    GAsyncResult *res,
                    gpointer      user_data)
{
  RotationFeature *self = user_data;
  GError          *error = NULL;
  GVariant        *ret;
  GVariant        *val = NULL;

  ret = g_dbus_connection_call_finish (G_DBUS_CONNECTION (source), res, &error);
  if (error != NULL)
    {
      if (!g_error_matches (error, G_IO_ERROR, G_IO_ERROR_CANCELLED) && !self->torn_down && self->tile != NULL)
        shopno_qs_tile_set_available (SHOPNO_QS_TILE (self->tile), FALSE, _("No accelerometer detected"));
      g_error_free (error);
      return;
    }

  g_variant_get (ret, "(v)", &val);
  self->has_accel = (val != NULL && g_variant_is_of_type (val, G_VARIANT_TYPE_BOOLEAN) && g_variant_get_boolean (val));
  if (val != NULL)
    g_variant_unref (val);
  g_variant_unref (ret);

  if (!self->torn_down && self->tile != NULL)
    shopno_qs_tile_set_available (SHOPNO_QS_TILE (self->tile),
                                  self->has_accel,
                                  self->has_accel ? NULL : _("No accelerometer detected"));
}

static void
on_rot_bus_ready (GObject      *source,
                  GAsyncResult *res,
                  gpointer      user_data)
{
  RotationFeature *self = user_data;
  GError          *error = NULL;
  GDBusConnection *bus;

  bus = g_bus_get_finish (res, &error);
  if (error != NULL)
    {
      if (!g_error_matches (error, G_IO_ERROR, G_IO_ERROR_CANCELLED) && !self->torn_down && self->tile != NULL)
        shopno_qs_tile_set_available (SHOPNO_QS_TILE (self->tile), FALSE, _("No accelerometer detected"));
      g_error_free (error);
      return;
    }

  g_dbus_connection_call (bus,
                          "net.hadess.SensorProxy",
                          "/net/hadess/SensorProxy",
                          "org.freedesktop.DBus.Properties",
                          "Get",
                          g_variant_new ("(ss)", "net.hadess.SensorProxy", "HasAccelerometer"),
                          G_VARIANT_TYPE ("(v)"),
                          G_DBUS_CALL_FLAGS_NONE,
                          -1,
                          self->cancellable,
                          on_accel_prop_done,
                          self);
  g_object_unref (bus);
}

static void
rotation_teardown (RotationFeature *self)
{
  if (self->torn_down)
    return;
  self->torn_down = TRUE;

  if (self->cancellable != NULL)
    {
      g_cancellable_cancel (self->cancellable);
      g_clear_object (&self->cancellable);
    }
  self->tile = NULL;
}

static void
rotation_free (gpointer data)
{
  RotationFeature *self = data;
  rotation_teardown (self);
  g_free (self);
}

void
win11_qs_rotation_attach (ShopnoQsWindow *window)
{
  RotationFeature *self = g_new0 (RotationFeature, 1);

  self->cancellable = g_cancellable_new ();
  g_object_set_data_full (G_OBJECT (window), "win11-qs-rotation", self, rotation_free);

  self->tile = shopno_qs_tile_new ("rotation-locked-symbolic", _("Rotation lock"), FALSE);
  shopno_qs_tile_set_available (SHOPNO_QS_TILE (self->tile), FALSE, _("No accelerometer detected"));
  g_signal_connect_swapped (self->tile, "destroy", G_CALLBACK (rotation_teardown), self);
  g_signal_connect_swapped (self->tile, "toggled", G_CALLBACK (on_rotation_clicked), self);
  shopno_qs_window_add_tile (window, WIN11_QS_TILE_ROTATION, self->tile);

  g_bus_get (G_BUS_TYPE_SYSTEM, self->cancellable, on_rot_bus_ready, self);
}
