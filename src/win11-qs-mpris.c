/*
 * Dynamic MPRIS2 media controls card shown only when a player is active.
 * GPL-2.0-or-later.
 */

#include "config.h"

#include <glib/gi18n-lib.h>

#include "shopno-qs-features.h"

typedef struct
{
  gchar    *bus_name;
  gchar    *title;
  gchar    *artist;
  gboolean  playing;
} MprisPlayer;

typedef struct
{
  GtkWidget       *card;
  GtkWidget       *title_label;
  GtkWidget       *artist_label;
  GtkWidget       *play_icon;
  GDBusConnection *bus;
  GCancellable    *cancellable;
  guint            sub_owner;
  guint            sub_props;
  GList           *players;
  gboolean         torn_down;
} MprisFeature;

static void
player_free (gpointer data)
{
  MprisPlayer *p = data;
  g_free (p->bus_name);
  g_free (p->title);
  g_free (p->artist);
  g_free (p);
}

static MprisPlayer *
find_player (MprisFeature *self,
             const gchar  *bus_name)
{
  for (GList *l = self->players; l != NULL; l = l->next)
    {
      MprisPlayer *p = l->data;
      if (g_strcmp0 (p->bus_name, bus_name) == 0)
        return p;
    }
  return NULL;
}

static MprisPlayer *
pick_active_player (MprisFeature *self)
{
  for (GList *l = self->players; l != NULL; l = l->next)
    {
      MprisPlayer *p = l->data;
      if (p->playing)
        return p;
    }
  return self->players != NULL ? self->players->data : NULL;
}

static void
mpris_update_ui (MprisFeature *self)
{
  MprisPlayer *p;

  if (self->torn_down || self->card == NULL)
    return;

  p = pick_active_player (self);
  if (p == NULL)
    {
      gtk_widget_hide (self->card);
      return;
    }

  gtk_label_set_text (GTK_LABEL (self->title_label),
                      p->title != NULL && *p->title != '\0' ? p->title
                      : (g_str_has_prefix (p->bus_name, "org.mpris.MediaPlayer2.")
                         ? p->bus_name + 23 : p->bus_name));

  if (p->artist != NULL && *p->artist != '\0')
    {
      gtk_label_set_text (GTK_LABEL (self->artist_label), p->artist);
      gtk_widget_show (self->artist_label);
    }
  else
    {
      gtk_widget_hide (self->artist_label);
    }

  gtk_image_set_from_icon_name (GTK_IMAGE (self->play_icon),
                                p->playing ? "media-playback-pause-symbolic" : "media-playback-start-symbolic",
                                GTK_ICON_SIZE_BUTTON);
  gtk_widget_show (self->card);
}

static void
apply_player_props (MprisPlayer *p,
                    GVariant    *dict)
{
  gchar    *status = NULL;
  GVariant *meta = NULL;

  if (g_variant_lookup (dict, "PlaybackStatus", "s", &status))
    {
      p->playing = (g_strcmp0 (status, "Playing") == 0);
      g_free (status);
    }

  meta = g_variant_lookup_value (dict, "Metadata", G_VARIANT_TYPE ("a{sv}"));
  if (meta != NULL)
    {
      gchar  *title = NULL;
      gchar **artists = NULL;

      if (g_variant_lookup (meta, "xesam:title", "s", &title))
        {
          g_free (p->title);
          p->title = title;
        }
      if (g_variant_lookup (meta, "xesam:artist", "^as", &artists))
        {
          g_free (p->artist);
          p->artist = (artists != NULL && artists[0] != NULL) ? g_strjoinv (", ", artists) : NULL;
          g_strfreev (artists);
        }
      g_variant_unref (meta);
    }
}

typedef struct
{
  MprisFeature *self;
  gchar        *bus_name;
} FetchCtx;

static void
on_get_all_done (GObject      *source,
                 GAsyncResult *res,
                 gpointer      user_data)
{
  FetchCtx    *ctx = user_data;
  GError      *error = NULL;
  GVariant    *ret;
  GVariant    *dict = NULL;
  MprisPlayer *p;

  ret = g_dbus_connection_call_finish (G_DBUS_CONNECTION (source), res, &error);
  if (error != NULL)
    {
      g_error_free (error);
      g_free (ctx->bus_name);
      g_free (ctx);
      return;
    }

  if (!ctx->self->torn_down)
    {
      p = find_player (ctx->self, ctx->bus_name);
      if (p == NULL)
        {
          p = g_new0 (MprisPlayer, 1);
          p->bus_name = g_strdup (ctx->bus_name);
          ctx->self->players = g_list_append (ctx->self->players, p);
        }
      g_variant_get (ret, "(@a{sv})", &dict);
      if (dict != NULL)
        {
          apply_player_props (p, dict);
          g_variant_unref (dict);
        }
      mpris_update_ui (ctx->self);
    }

  g_variant_unref (ret);
  g_free (ctx->bus_name);
  g_free (ctx);
}

static void
fetch_player (MprisFeature *self,
              const gchar  *bus_name)
{
  FetchCtx *ctx;

  if (self->bus == NULL || self->torn_down)
    return;

  ctx = g_new0 (FetchCtx, 1);
  ctx->self = self;
  ctx->bus_name = g_strdup (bus_name);

  g_dbus_connection_call (self->bus,
                          bus_name,
                          "/org/mpris/MediaPlayer2",
                          "org.freedesktop.DBus.Properties",
                          "GetAll",
                          g_variant_new ("(s)", "org.mpris.MediaPlayer2.Player"),
                          G_VARIANT_TYPE ("(a{sv})"),
                          G_DBUS_CALL_FLAGS_NONE,
                          -1,
                          self->cancellable,
                          on_get_all_done,
                          ctx);
}

static void
on_mpris_props_changed (GDBusConnection *conn,
                        const gchar     *sender_name,
                        const gchar     *object_path,
                        const gchar     *interface_name,
                        const gchar     *signal_name,
                        GVariant        *parameters,
                        gpointer         user_data)
{
  MprisFeature *self = user_data;
  const gchar  *iface = NULL;
  GVariant     *changed = NULL;
  MprisPlayer  *p;

  if (self->torn_down || sender_name == NULL || parameters == NULL)
    return;

  g_variant_get (parameters, "(&s@a{sv}as)", &iface, &changed, NULL);
  if (g_strcmp0 (iface, "org.mpris.MediaPlayer2.Player") != 0)
    {
      if (changed != NULL)
        g_variant_unref (changed);
      return;
    }

  p = find_player (self, sender_name);
  if (p == NULL)
    {
      if (changed != NULL)
        g_variant_unref (changed);
      fetch_player (self, sender_name);
      return;
    }

  if (changed != NULL)
    {
      apply_player_props (p, changed);
      g_variant_unref (changed);
    }
  mpris_update_ui (self);
}

static void
on_name_owner_changed (GDBusConnection *conn,
                       const gchar     *sender_name,
                       const gchar     *object_path,
                       const gchar     *interface_name,
                       const gchar     *signal_name,
                       GVariant        *parameters,
                       gpointer         user_data)
{
  MprisFeature *self = user_data;
  const gchar  *name = NULL;
  const gchar  *old_owner = NULL;
  const gchar  *new_owner = NULL;

  if (self->torn_down || parameters == NULL)
    return;

  g_variant_get (parameters, "(&s&s&s)", &name, &old_owner, &new_owner);
  if (name == NULL || !g_str_has_prefix (name, "org.mpris.MediaPlayer2."))
    return;

  if (new_owner == NULL || *new_owner == '\0')
    {
      MprisPlayer *p = find_player (self, name);
      if (p != NULL)
        {
          self->players = g_list_remove (self->players, p);
          player_free (p);
          mpris_update_ui (self);
        }
    }
  else
    {
      fetch_player (self, name);
    }
}

static void
on_list_names_done (GObject      *source,
                    GAsyncResult *res,
                    gpointer      user_data)
{
  MprisFeature *self = user_data;
  GError       *error = NULL;
  GVariant     *ret;
  GVariantIter *iter = NULL;
  const gchar  *name = NULL;

  ret = g_dbus_connection_call_finish (G_DBUS_CONNECTION (source), res, &error);
  if (error != NULL)
    {
      g_error_free (error);
      return;
    }

  if (!self->torn_down)
    {
      g_variant_get (ret, "(as)", &iter);
      while (iter != NULL && g_variant_iter_loop (iter, "&s", &name))
        if (g_str_has_prefix (name, "org.mpris.MediaPlayer2."))
          fetch_player (self, name);
      if (iter != NULL)
        g_variant_iter_free (iter);
    }
  g_variant_unref (ret);
}

static void
call_player_method (MprisFeature *self,
                    const gchar  *method)
{
  MprisPlayer *p = pick_active_player (self);

  if (p == NULL || self->bus == NULL || self->torn_down)
    return;

  g_dbus_connection_call (self->bus,
                          p->bus_name,
                          "/org/mpris/MediaPlayer2",
                          "org.mpris.MediaPlayer2.Player",
                          method,
                          NULL,
                          NULL,
                          G_DBUS_CALL_FLAGS_NONE,
                          -1,
                          self->cancellable,
                          NULL,
                          NULL);
}

static void
on_prev_clicked (MprisFeature *self)
{
  call_player_method (self, "Previous");
}

static void
on_play_clicked (MprisFeature *self)
{
  call_player_method (self, "PlayPause");
}

static void
on_next_clicked (MprisFeature *self)
{
  call_player_method (self, "Next");
}

static void
on_mpris_bus_ready (GObject      *source,
                    GAsyncResult *res,
                    gpointer      user_data)
{
  MprisFeature    *self = user_data;
  GError          *error = NULL;
  GDBusConnection *bus;

  bus = g_bus_get_finish (res, &error);
  if (error != NULL)
    {
      g_error_free (error);
      return;
    }

  self->bus = bus;
  self->sub_owner = g_dbus_connection_signal_subscribe (bus,
                                                          "org.freedesktop.DBus",
                                                          "org.freedesktop.DBus",
                                                          "NameOwnerChanged",
                                                          "/org/freedesktop/DBus",
                                                          NULL,
                                                          G_DBUS_SIGNAL_FLAGS_NONE,
                                                          on_name_owner_changed,
                                                          self,
                                                          NULL);
  self->sub_props = g_dbus_connection_signal_subscribe (bus,
                                                          NULL,
                                                          "org.freedesktop.DBus.Properties",
                                                          "PropertiesChanged",
                                                          "/org/mpris/MediaPlayer2",
                                                          NULL,
                                                          G_DBUS_SIGNAL_FLAGS_NONE,
                                                          on_mpris_props_changed,
                                                          self,
                                                          NULL);
  g_dbus_connection_call (bus,
                          "org.freedesktop.DBus",
                          "/org/freedesktop/DBus",
                          "org.freedesktop.DBus",
                          "ListNames",
                          NULL,
                          G_VARIANT_TYPE ("(as)"),
                          G_DBUS_CALL_FLAGS_NONE,
                          -1,
                          self->cancellable,
                          on_list_names_done,
                          self);
}

static void
mpris_teardown (MprisFeature *self)
{
  if (self->torn_down)
    return;
  self->torn_down = TRUE;

  if (self->cancellable != NULL)
    {
      g_cancellable_cancel (self->cancellable);
      g_clear_object (&self->cancellable);
    }
  if (self->bus != NULL)
    {
      if (self->sub_owner != 0)
        {
          g_dbus_connection_signal_unsubscribe (self->bus, self->sub_owner);
          self->sub_owner = 0;
        }
      if (self->sub_props != 0)
        {
          g_dbus_connection_signal_unsubscribe (self->bus, self->sub_props);
          self->sub_props = 0;
        }
      g_clear_object (&self->bus);
    }
  self->card = NULL;
  self->title_label = NULL;
  self->artist_label = NULL;
  self->play_icon = NULL;
}

static void
mpris_free (gpointer data)
{
  MprisFeature *self = data;
  mpris_teardown (self);
  g_list_free_full (self->players, player_free);
  g_free (self);
}

void
win11_qs_mpris_attach (ShopnoQsWindow *window)
{
  MprisFeature *self = g_new0 (MprisFeature, 1);
  GtkWidget    *info;
  GtkWidget    *controls;
  GtkWidget    *icon;
  GtkWidget    *btn;

  self->cancellable = g_cancellable_new ();
  g_object_set_data_full (G_OBJECT (window), "win11-qs-mpris", self, mpris_free);

  self->card = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 8);
  gtk_style_context_add_class (gtk_widget_get_style_context (self->card), "qs-mpris-bar");

  icon = gtk_image_new_from_icon_name ("audio-x-generic-symbolic", GTK_ICON_SIZE_BUTTON);
  gtk_box_pack_start (GTK_BOX (self->card), icon, FALSE, FALSE, 0);

  info = gtk_box_new (GTK_ORIENTATION_VERTICAL, 1);
  self->title_label = gtk_label_new (NULL);
  gtk_label_set_xalign (GTK_LABEL (self->title_label), 0.0);
  gtk_label_set_ellipsize (GTK_LABEL (self->title_label), PANGO_ELLIPSIZE_END);
  gtk_label_set_width_chars (GTK_LABEL (self->title_label), 1);
  gtk_label_set_max_width_chars (GTK_LABEL (self->title_label), 1);
  gtk_widget_set_hexpand (self->title_label, TRUE);
  gtk_style_context_add_class (gtk_widget_get_style_context (self->title_label), "qs-mpris-title");
  gtk_box_pack_start (GTK_BOX (info), self->title_label, FALSE, FALSE, 0);

  self->artist_label = gtk_label_new (NULL);
  gtk_label_set_xalign (GTK_LABEL (self->artist_label), 0.0);
  gtk_label_set_ellipsize (GTK_LABEL (self->artist_label), PANGO_ELLIPSIZE_END);
  gtk_label_set_width_chars (GTK_LABEL (self->artist_label), 1);
  gtk_label_set_max_width_chars (GTK_LABEL (self->artist_label), 1);
  gtk_widget_set_hexpand (self->artist_label, TRUE);
  gtk_style_context_add_class (gtk_widget_get_style_context (self->artist_label), "qs-mpris-artist");
  gtk_box_pack_start (GTK_BOX (info), self->artist_label, FALSE, FALSE, 0);
  gtk_box_pack_start (GTK_BOX (self->card), info, TRUE, TRUE, 0);

  controls = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 2);
  btn = gtk_button_new_from_icon_name ("media-skip-backward-symbolic", GTK_ICON_SIZE_MENU);
  gtk_button_set_relief (GTK_BUTTON (btn), GTK_RELIEF_NONE);
  gtk_widget_set_can_focus (btn, FALSE);
  g_signal_connect_swapped (btn, "clicked", G_CALLBACK (on_prev_clicked), self);
  gtk_box_pack_start (GTK_BOX (controls), btn, FALSE, FALSE, 0);

  btn = gtk_button_new ();
  self->play_icon = gtk_image_new_from_icon_name ("media-playback-start-symbolic", GTK_ICON_SIZE_BUTTON);
  gtk_container_add (GTK_CONTAINER (btn), self->play_icon);
  gtk_button_set_relief (GTK_BUTTON (btn), GTK_RELIEF_NONE);
  gtk_widget_set_can_focus (btn, FALSE);
  g_signal_connect_swapped (btn, "clicked", G_CALLBACK (on_play_clicked), self);
  gtk_box_pack_start (GTK_BOX (controls), btn, FALSE, FALSE, 0);

  btn = gtk_button_new_from_icon_name ("media-skip-forward-symbolic", GTK_ICON_SIZE_MENU);
  gtk_button_set_relief (GTK_BUTTON (btn), GTK_RELIEF_NONE);
  gtk_widget_set_can_focus (btn, FALSE);
  g_signal_connect_swapped (btn, "clicked", G_CALLBACK (on_next_clicked), self);
  gtk_box_pack_start (GTK_BOX (controls), btn, FALSE, FALSE, 0);

  gtk_box_pack_end (GTK_BOX (self->card), controls, FALSE, FALSE, 0);

  gtk_widget_show_all (self->card);
  gtk_widget_set_no_show_all (self->card, TRUE);
  gtk_widget_hide (self->card);

  g_signal_connect_swapped (self->card, "destroy", G_CALLBACK (mpris_teardown), self);
  shopno_qs_window_set_media_widget (window, self->card);

  g_bus_get (G_BUS_TYPE_SESSION, self->cancellable, on_mpris_bus_ready, self);
}
