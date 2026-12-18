/*
 * Windows 11-style Accessibility split tile and quick launcher page.
 * GPL-2.0-or-later.
 */

#include "config.h"

#include <glib/gi18n-lib.h>

#include "shopno-qs-features.h"
#include "shopno-qs-tile.h"

typedef struct
{
  ShopnoQsWindow *window;
  GtkWidget      *orca_label;
  gboolean        torn_down;
} AccessFeature;

static gboolean
is_process_running (const gchar *name)
{
  gchar *argv[] = { "pgrep", "-x", (gchar *) name, NULL };
  gint   status = -1;

  if (!g_spawn_sync (NULL, argv, NULL, G_SPAWN_SEARCH_PATH | G_SPAWN_STDOUT_TO_DEV_NULL | G_SPAWN_STDERR_TO_DEV_NULL,
                     NULL, NULL, NULL, NULL, &status, NULL))
    return FALSE;

  return g_spawn_check_wait_status (status, NULL);
}

static void
access_spawn_cmd (const gchar *cmd)
{
  gchar  *path = g_find_program_in_path (cmd);
  GError *error = NULL;

  if (path == NULL)
    return;

  {
    gchar *argv[] = { path, NULL };
    if (!g_spawn_async (NULL, argv, NULL, G_SPAWN_DEFAULT, NULL, NULL, NULL, &error))
      g_clear_error (&error);
  }
  g_free (path);
}

static void
access_update_orca (AccessFeature *self)
{
  if (self->torn_down || self->orca_label == NULL)
    return;

  gtk_label_set_text (GTK_LABEL (self->orca_label),
                      is_process_running ("orca") ? _("On — click to stop") : _("Off — click to start"));
}

static void
on_orca_clicked (GtkWidget     *btn,
                 AccessFeature *self)
{
  if (is_process_running ("orca"))
    {
      gchar *argv[] = { "pkill", "-x", "orca", NULL };
      g_spawn_async (NULL, argv, NULL, G_SPAWN_SEARCH_PATH, NULL, NULL, NULL, NULL);
    }
  else
    {
      access_spawn_cmd ("orca");
    }

  gtk_label_set_text (GTK_LABEL (self->orca_label), _("Updating…"));
}

static void
on_launch_clicked (GtkWidget *btn,
                   gpointer   user_data)
{
  const gchar *cmd = user_data;
  access_spawn_cmd (cmd);
}

static GtkWidget *
make_action_row (const gchar  *icon_name,
                 const gchar  *title,
                 const gchar  *subtitle,
                 GtkWidget   **subtitle_out)
{
  GtkWidget *btn = gtk_button_new ();
  GtkWidget *hbox = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 10);
  GtkWidget *vbox = gtk_box_new (GTK_ORIENTATION_VERTICAL, 1);
  GtkWidget *icon = gtk_image_new_from_icon_name (icon_name, GTK_ICON_SIZE_BUTTON);
  GtkWidget *t = gtk_label_new (title);
  GtkWidget *s = gtk_label_new (subtitle);

  gtk_button_set_relief (GTK_BUTTON (btn), GTK_RELIEF_NONE);
  gtk_style_context_add_class (gtk_widget_get_style_context (btn), "qs-list-row");
  gtk_container_add (GTK_CONTAINER (btn), hbox);
  gtk_box_pack_start (GTK_BOX (hbox), icon, FALSE, FALSE, 0);

  gtk_label_set_xalign (GTK_LABEL (t), 0.0);
  gtk_box_pack_start (GTK_BOX (vbox), t, FALSE, FALSE, 0);

  gtk_label_set_xalign (GTK_LABEL (s), 0.0);
  gtk_style_context_add_class (gtk_widget_get_style_context (s), "shopno-qs-row-subtitle");
  gtk_box_pack_start (GTK_BOX (vbox), s, FALSE, FALSE, 0);

  gtk_box_pack_start (GTK_BOX (hbox), vbox, TRUE, TRUE, 0);
  if (subtitle_out != NULL)
    *subtitle_out = s;

  return btn;
}

static const gchar *
find_osk_binary (void)
{
  static const gchar * const candidates[] = { "onboard", "florence", "matchbox-keyboard", NULL };
  for (gint i = 0; candidates[i] != NULL; i++)
    {
      gchar *path = g_find_program_in_path (candidates[i]);
      if (path != NULL)
        {
          g_free (path);
          return candidates[i];
        }
    }
  return NULL;
}

static void
on_access_open (AccessFeature *self)
{
  access_update_orca (self);
  shopno_qs_window_show_page (self->window, "accessibility");
}

static void
access_teardown (AccessFeature *self)
{
  self->torn_down = TRUE;
  self->orca_label = NULL;
}

static void
access_free (gpointer data)
{
  AccessFeature *self = data;
  access_teardown (self);
  g_free (self);
}

void
win11_qs_accessibility_attach (ShopnoQsWindow *window)
{
  AccessFeature *self = g_new0 (AccessFeature, 1);
  GtkWidget     *tile;
  GtkWidget     *page;
  GtkWidget     *row;
  const gchar   *osk;

  self->window = window;
  g_object_set_data_full (G_OBJECT (window), "win11-qs-accessibility", self, access_free);

  tile = shopno_qs_tile_new ("preferences-desktop-accessibility-symbolic", _("Accessibility"), TRUE);
  g_signal_connect_swapped (tile, "destroy", G_CALLBACK (access_teardown), self);
  g_signal_connect_swapped (tile, "clicked", G_CALLBACK (on_access_open), self);
  g_signal_connect_swapped (tile, "details-clicked", G_CALLBACK (on_access_open), self);
  shopno_qs_window_add_tile (window, WIN11_QS_TILE_ACCESSIBILITY, tile);

  page = gtk_box_new (GTK_ORIENTATION_VERTICAL, 4);

  if (g_find_program_in_path ("orca") != NULL)
    {
      row = make_action_row ("audio-speakers-symbolic", _("Screen reader (Orca)"), _("Off"), &self->orca_label);
      g_signal_connect (row, "clicked", G_CALLBACK (on_orca_clicked), self);
      gtk_box_pack_start (GTK_BOX (page), row, FALSE, FALSE, 0);
    }

  osk = find_osk_binary ();
  row = make_action_row ("input-keyboard-symbolic", _("On-screen keyboard"),
                         osk != NULL ? _("Launch virtual keyboard") : _("Not installed (install onboard)"),
                         NULL);
  if (osk != NULL)
    g_signal_connect (row, "clicked", G_CALLBACK (on_launch_clicked), (gpointer) osk);
  else
    gtk_widget_set_sensitive (row, FALSE);
  gtk_box_pack_start (GTK_BOX (page), row, FALSE, FALSE, 0);

  row = make_action_row ("zoom-in-symbolic", _("Screen zoom & compositor"),
                         _("Open Window Manager Tweaks"), NULL);
  g_signal_connect (row, "clicked", G_CALLBACK (on_launch_clicked), (gpointer) "xfwm4-tweaks-settings");
  gtk_box_pack_start (GTK_BOX (page), row, FALSE, FALSE, 0);

  row = make_action_row ("preferences-desktop-accessibility-symbolic", _("All accessibility settings"),
                         _("Keyboard, mouse & assistive tools"), NULL);
  g_signal_connect (row, "clicked", G_CALLBACK (on_launch_clicked), (gpointer) "xfce4-accessibility-settings");
  gtk_box_pack_start (GTK_BOX (page), row, FALSE, FALSE, 0);

  gtk_widget_show_all (page);
  shopno_qs_window_add_page (window, "accessibility", _("Accessibility"), page);
}
