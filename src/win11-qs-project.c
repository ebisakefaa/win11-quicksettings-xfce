/*
 * Windows 11-style Project split tile (Win+P display modes via xrandr).
 * GPL-2.0-or-later.
 */

#include "config.h"

#include <string.h>
#include <glib/gi18n-lib.h>

#include "shopno-qs-features.h"
#include "shopno-qs-tile.h"

typedef enum
{
  PROJECT_PC_ONLY,
  PROJECT_DUPLICATE,
  PROJECT_EXTEND,
  PROJECT_SECOND_ONLY,
} ProjectMode;

typedef struct
{
  ShopnoQsWindow *window;
  GtkWidget      *status_label;
  GtkWidget      *btn_pc;
  GtkWidget      *btn_dup;
  GtkWidget      *btn_ext;
  GtkWidget      *btn_sec;
  GCancellable   *cancellable;
  gchar          *primary;
  gchar          *secondary;
  gboolean        torn_down;
} ProjectFeature;

static void
project_update_ui (ProjectFeature *self)
{
  gboolean dual;

  if (self->torn_down || self->btn_dup == NULL)
    return;

  dual = (self->primary != NULL && self->secondary != NULL);
  gtk_widget_set_sensitive (self->btn_pc, self->primary != NULL);
  gtk_widget_set_sensitive (self->btn_dup, dual);
  gtk_widget_set_sensitive (self->btn_ext, dual);
  gtk_widget_set_sensitive (self->btn_sec, dual);

  if (dual)
    {
      gchar *msg = g_strdup_printf (_("%s + %s"), self->primary, self->secondary);
      gtk_label_set_text (GTK_LABEL (self->status_label), msg);
      g_free (msg);
    }
  else
    {
      gtk_label_set_text (GTK_LABEL (self->status_label),
                          _("No second display detected. Connect an external monitor to duplicate or extend."));
    }
}

static void
on_xrandr_query_done (GObject      *source,
                      GAsyncResult *res,
                      gpointer      user_data)
{
  ProjectFeature *self = user_data;
  GError         *error = NULL;
  gchar          *out = NULL;
  gchar         **lines;
  gchar          *first = NULL;
  gchar          *second = NULL;
  gchar          *prim = NULL;

  if (!g_subprocess_communicate_utf8_finish (G_SUBPROCESS (source), res, &out, NULL, &error))
    {
      if (error != NULL && g_error_matches (error, G_IO_ERROR, G_IO_ERROR_CANCELLED))
        {
          g_error_free (error);
          return;
        }
      g_clear_error (&error);
      g_free (out);
      return;
    }

  lines = g_strsplit (out != NULL ? out : "", "\n", -1);
  for (gint i = 0; lines[i] != NULL; i++)
    {
      const gchar *marker = strstr (lines[i], " connected");
      gchar       *sp;
      gchar       *name;

      if (marker == NULL)
        continue;
      sp = strchr (lines[i], ' ');
      if (sp == NULL || sp == lines[i])
        continue;
      name = g_strndup (lines[i], (gsize) (sp - lines[i]));
      if (strstr (lines[i], " primary ") != NULL && prim == NULL)
        prim = g_strdup (name);
      if (first == NULL)
        first = name;
      else if (second == NULL)
        second = name;
      else
        g_free (name);
    }
  g_strfreev (lines);
  g_free (out);

  g_clear_pointer (&self->primary, g_free);
  g_clear_pointer (&self->secondary, g_free);

  if (prim != NULL && second != NULL && g_strcmp0 (prim, second) == 0)
    {
      self->primary = prim;
      self->secondary = first;
    }
  else if (prim != NULL)
    {
      self->primary = prim;
      self->secondary = (g_strcmp0 (first, prim) == 0) ? second : first;
      if (self->secondary == second)
        g_free (first);
      else
        g_free (second);
    }
  else
    {
      self->primary = first;
      self->secondary = second;
    }

  project_update_ui (self);
}

static void
project_refresh (ProjectFeature *self)
{
  GSubprocess *proc;
  GError      *error = NULL;

  if (self->torn_down)
    return;

  proc = g_subprocess_new (G_SUBPROCESS_FLAGS_STDOUT_PIPE | G_SUBPROCESS_FLAGS_STDERR_SILENCE,
                           &error, "xrandr", "--query", NULL);
  if (proc == NULL)
    {
      g_clear_error (&error);
      return;
    }

  g_subprocess_communicate_utf8_async (proc, NULL, self->cancellable, on_xrandr_query_done, self);
  g_object_unref (proc);
}

static void
on_mode_clicked (GtkWidget      *btn,
                 ProjectFeature *self)
{
  ProjectMode  mode = (ProjectMode) GPOINTER_TO_INT (g_object_get_data (G_OBJECT (btn), "qs-proj-mode"));
  GError      *error = NULL;
  const gchar *p = self->primary;
  const gchar *s = self->secondary;
  gchar       *argv[12];
  gint         i = 0;

  if (p == NULL)
    return;

  argv[i++] = "xrandr";
  switch (mode)
    {
    case PROJECT_PC_ONLY:
      argv[i++] = "--output"; argv[i++] = (gchar *) p; argv[i++] = "--auto"; argv[i++] = "--primary";
      if (s != NULL)
        { argv[i++] = "--output"; argv[i++] = (gchar *) s; argv[i++] = "--off"; }
      break;

    case PROJECT_DUPLICATE:
      if (s == NULL) return;
      argv[i++] = "--output"; argv[i++] = (gchar *) p; argv[i++] = "--auto"; argv[i++] = "--primary";
      argv[i++] = "--output"; argv[i++] = (gchar *) s; argv[i++] = "--auto"; argv[i++] = "--same-as"; argv[i++] = (gchar *) p;
      break;

    case PROJECT_EXTEND:
      if (s == NULL) return;
      argv[i++] = "--output"; argv[i++] = (gchar *) p; argv[i++] = "--auto"; argv[i++] = "--primary";
      argv[i++] = "--output"; argv[i++] = (gchar *) s; argv[i++] = "--auto"; argv[i++] = "--right-of"; argv[i++] = (gchar *) p;
      break;

    case PROJECT_SECOND_ONLY:
      if (s == NULL) return;
      argv[i++] = "--output"; argv[i++] = (gchar *) p; argv[i++] = "--off";
      argv[i++] = "--output"; argv[i++] = (gchar *) s; argv[i++] = "--auto"; argv[i++] = "--primary";
      break;
    }
  argv[i] = NULL;

  if (!g_spawn_async (NULL, argv, NULL, G_SPAWN_SEARCH_PATH, NULL, NULL, NULL, &error))
    g_clear_error (&error);
}

static void
on_display_settings_clicked (GtkWidget *btn,
                             gpointer   user_data)
{
  gchar *path = g_find_program_in_path ("xfce4-display-settings");
  if (path != NULL)
    {
      gchar *argv[] = { path, NULL };
      g_spawn_async (NULL, argv, NULL, G_SPAWN_DEFAULT, NULL, NULL, NULL, NULL);
      g_free (path);
    }
}

static GtkWidget *
make_mode_row (ProjectFeature *self,
               const gchar    *icon_name,
               const gchar    *label,
               ProjectMode     mode)
{
  GtkWidget *btn = gtk_button_new ();
  GtkWidget *hbox = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 10);
  GtkWidget *icon = gtk_image_new_from_icon_name (icon_name, GTK_ICON_SIZE_BUTTON);
  GtkWidget *lbl = gtk_label_new (label);

  gtk_button_set_relief (GTK_BUTTON (btn), GTK_RELIEF_NONE);
  gtk_style_context_add_class (gtk_widget_get_style_context (btn), "qs-list-row");
  gtk_container_add (GTK_CONTAINER (btn), hbox);
  gtk_box_pack_start (GTK_BOX (hbox), icon, FALSE, FALSE, 0);
  gtk_label_set_xalign (GTK_LABEL (lbl), 0.0);
  gtk_box_pack_start (GTK_BOX (hbox), lbl, TRUE, TRUE, 0);

  g_object_set_data (G_OBJECT (btn), "qs-proj-mode", GINT_TO_POINTER ((gint) mode));
  g_signal_connect (btn, "clicked", G_CALLBACK (on_mode_clicked), self);
  return btn;
}

static void
on_project_open (ProjectFeature *self)
{
  project_refresh (self);
  shopno_qs_window_show_page (self->window, "project");
}

static void
project_teardown (ProjectFeature *self)
{
  if (self->torn_down)
    return;
  self->torn_down = TRUE;

  if (self->cancellable != NULL)
    {
      g_cancellable_cancel (self->cancellable);
      g_clear_object (&self->cancellable);
    }
  self->status_label = NULL;
  self->btn_pc = NULL;
  self->btn_dup = NULL;
  self->btn_ext = NULL;
  self->btn_sec = NULL;
}

static void
project_free (gpointer data)
{
  ProjectFeature *self = data;
  project_teardown (self);
  g_free (self->primary);
  g_free (self->secondary);
  g_free (self);
}

void
win11_qs_project_attach (ShopnoQsWindow *window)
{
  ProjectFeature *self = g_new0 (ProjectFeature, 1);
  GtkWidget      *tile;
  GtkWidget      *page;
  GtkWidget      *settings_btn;

  self->window = window;
  self->cancellable = g_cancellable_new ();
  g_object_set_data_full (G_OBJECT (window), "win11-qs-project", self, project_free);

  tile = shopno_qs_tile_new ("video-display-symbolic", _("Project"), TRUE);
  g_signal_connect_swapped (tile, "destroy", G_CALLBACK (project_teardown), self);
  g_signal_connect_swapped (tile, "clicked", G_CALLBACK (on_project_open), self);
  g_signal_connect_swapped (tile, "details-clicked", G_CALLBACK (on_project_open), self);
  shopno_qs_window_add_tile (window, WIN11_QS_TILE_PROJECT, tile);

  page = gtk_box_new (GTK_ORIENTATION_VERTICAL, 4);

  self->status_label = gtk_label_new (_("Checking connected displays…"));
  gtk_label_set_line_wrap (GTK_LABEL (self->status_label), TRUE);
  gtk_label_set_xalign (GTK_LABEL (self->status_label), 0.0);
  gtk_style_context_add_class (gtk_widget_get_style_context (self->status_label), "shopno-qs-dim");
  gtk_box_pack_start (GTK_BOX (page), self->status_label, FALSE, FALSE, 4);

  self->btn_pc = make_mode_row (self, "computer-symbolic", _("PC screen only"), PROJECT_PC_ONLY);
  self->btn_dup = make_mode_row (self, "view-mirror-symbolic", _("Duplicate"), PROJECT_DUPLICATE);
  self->btn_ext = make_mode_row (self, "video-joined-displays-symbolic", _("Extend"), PROJECT_EXTEND);
  self->btn_sec = make_mode_row (self, "video-display-symbolic", _("Second screen only"), PROJECT_SECOND_ONLY);

  gtk_box_pack_start (GTK_BOX (page), self->btn_pc, FALSE, FALSE, 0);
  gtk_box_pack_start (GTK_BOX (page), self->btn_dup, FALSE, FALSE, 0);
  gtk_box_pack_start (GTK_BOX (page), self->btn_ext, FALSE, FALSE, 0);
  gtk_box_pack_start (GTK_BOX (page), self->btn_sec, FALSE, FALSE, 0);

  if (g_find_program_in_path ("xfce4-display-settings") != NULL)
    {
      settings_btn = gtk_button_new_with_label (_("Display settings"));
      gtk_button_set_relief (GTK_BUTTON (settings_btn), GTK_RELIEF_NONE);
      gtk_style_context_add_class (gtk_widget_get_style_context (settings_btn), "shopno-qs-page-link");
      g_signal_connect (settings_btn, "clicked", G_CALLBACK (on_display_settings_clicked), NULL);
      gtk_box_pack_start (GTK_BOX (page), settings_btn, FALSE, FALSE, 0);
    }

  gtk_widget_show_all (page);
  shopno_qs_window_add_page (window, "project", _("Project"), page);

  project_refresh (self);
}
