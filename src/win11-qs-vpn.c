/*
 * Windows 11-style VPN tile and connection picker backed by libnm.
 * GPL-2.0-or-later.
 */

#include "config.h"

#include <glib/gi18n-lib.h>
#include <NetworkManager.h>

#include "shopno-qs-features.h"
#include "shopno-qs-tile.h"

typedef struct
{
  ShopnoQsWindow *window;
  GtkWidget      *tile;
  GtkWidget      *list;
  GtkWidget      *status_label;
  NMClient       *client;
  GCancellable   *cancellable;
  gchar          *last_uuid;
  gboolean        torn_down;
} VpnFeature;

static gboolean
is_vpn_connection (NMConnection *conn)
{
  const gchar *type;

  if (conn == NULL)
    return FALSE;

  type = nm_connection_get_connection_type (conn);
  return g_strcmp0 (type, "vpn") == 0 || g_strcmp0 (type, "wireguard") == 0;
}

static gboolean
is_vpn_active_conn (NMActiveConnection *ac)
{
  const gchar *type;

  if (ac == NULL)
    return FALSE;

  if (nm_active_connection_get_vpn (ac))
    return TRUE;

  type = nm_active_connection_get_connection_type (ac);
  return g_strcmp0 (type, "vpn") == 0 || g_strcmp0 (type, "wireguard") == 0;
}

static NMActiveConnection *
find_active_vpn (NMClient    *client,
                 const gchar *uuid)
{
  const GPtrArray *acs;

  if (client == NULL)
    return NULL;

  acs = nm_client_get_active_connections (client);
  if (acs == NULL)
    return NULL;

  for (guint i = 0; i < acs->len; i++)
    {
      NMActiveConnection *ac = g_ptr_array_index (acs, i);
      if (!is_vpn_active_conn (ac))
        continue;
      if (uuid == NULL || g_strcmp0 (nm_active_connection_get_uuid (ac), uuid) == 0)
        return ac;
    }

  return NULL;
}

static NMConnection *
find_vpn_by_uuid (NMClient    *client,
                  const gchar *uuid)
{
  const GPtrArray *conns;
  NMConnection    *first = NULL;

  if (client == NULL)
    return NULL;

  conns = nm_client_get_connections (client);
  if (conns == NULL)
    return NULL;

  for (guint i = 0; i < conns->len; i++)
    {
      NMConnection *conn = NM_CONNECTION (g_ptr_array_index (conns, i));
      if (!is_vpn_connection (conn))
        continue;
      if (first == NULL)
        first = conn;
      if (uuid != NULL && g_strcmp0 (nm_connection_get_uuid (conn), uuid) == 0)
        return conn;
    }

  return first;
}

static void
on_activate_done (GObject      *source,
                  GAsyncResult *res,
                  gpointer      user_data)
{
  NMActiveConnection *ac;
  GError             *error = NULL;

  ac = nm_client_activate_connection_finish (NM_CLIENT (source), res, &error);
  if (error != NULL)
    {
      if (!g_error_matches (error, G_IO_ERROR, G_IO_ERROR_CANCELLED))
        g_warning ("VPN activate failed: %s", error->message);
      g_error_free (error);
      return;
    }
  g_clear_object (&ac);
}

static void
on_deactivate_done (GObject      *source,
                    GAsyncResult *res,
                    gpointer      user_data)
{
  GError *error = NULL;

  if (!nm_client_deactivate_connection_finish (NM_CLIENT (source), res, &error))
    {
      if (error != NULL && !g_error_matches (error, G_IO_ERROR, G_IO_ERROR_CANCELLED))
        g_warning ("VPN deactivate failed: %s", error->message);
      g_clear_error (&error);
    }
}

static void
vpn_toggle_uuid (VpnFeature  *self,
                 const gchar *uuid)
{
  NMActiveConnection *ac;
  NMConnection       *conn;

  if (self->client == NULL || self->torn_down)
    return;

  ac = find_active_vpn (self->client, uuid);
  if (ac != NULL)
    {
      nm_client_deactivate_connection_async (self->client, ac, self->cancellable, on_deactivate_done, NULL);
      return;
    }

  conn = find_vpn_by_uuid (self->client, uuid);
  if (conn == NULL)
    {
      shopno_qs_window_show_page (self->window, "vpn");
      return;
    }

  g_free (self->last_uuid);
  self->last_uuid = g_strdup (nm_connection_get_uuid (conn));
  nm_client_activate_connection_async (self->client, conn, NULL, NULL,
                                       self->cancellable, on_activate_done, NULL);
}

static void
on_vpn_row_clicked (GtkWidget  *btn,
                    VpnFeature *self)
{
  const gchar *uuid = g_object_get_data (G_OBJECT (btn), "qs-vpn-uuid");
  vpn_toggle_uuid (self, uuid);
}

static void
on_manage_vpn_clicked (GtkWidget  *btn,
                       VpnFeature *self)
{
  gchar *cmd = g_find_program_in_path ("nm-connection-editor");
  if (cmd != NULL)
    {
      gchar  *argv[] = { cmd, NULL };
      GError *error = NULL;
      if (!g_spawn_async (NULL, argv, NULL, G_SPAWN_DEFAULT, NULL, NULL, NULL, &error))
        g_clear_error (&error);
      g_free (cmd);
    }
}

static void
vpn_refresh (VpnFeature *self)
{
  NMActiveConnection *active;
  const GPtrArray    *conns;
  GList              *children;
  guint               vpn_count = 0;

  if (self->torn_down || self->tile == NULL)
    return;

  if (self->client == NULL)
    {
      shopno_qs_tile_set_label (SHOPNO_QS_TILE (self->tile), _("VPN"));
      shopno_qs_tile_set_active (SHOPNO_QS_TILE (self->tile), FALSE);
      return;
    }

  active = find_active_vpn (self->client, NULL);
  if (active != NULL)
    {
      const gchar *id = nm_active_connection_get_id (active);
      shopno_qs_tile_set_active (SHOPNO_QS_TILE (self->tile), TRUE);
      shopno_qs_tile_set_label (SHOPNO_QS_TILE (self->tile), id != NULL && *id != '\0' ? id : _("VPN"));
      g_free (self->last_uuid);
      self->last_uuid = g_strdup (nm_active_connection_get_uuid (active));
    }
  else
    {
      shopno_qs_tile_set_active (SHOPNO_QS_TILE (self->tile), FALSE);
      shopno_qs_tile_set_label (SHOPNO_QS_TILE (self->tile), _("VPN"));
    }

  if (self->list == NULL)
    return;

  children = gtk_container_get_children (GTK_CONTAINER (self->list));
  for (GList *l = children; l != NULL; l = l->next)
    gtk_widget_destroy (GTK_WIDGET (l->data));
  g_list_free (children);

  conns = nm_client_get_connections (self->client);
  for (guint i = 0; conns != NULL && i < conns->len; i++)
    {
      NMConnection       *conn = NM_CONNECTION (g_ptr_array_index (conns, i));
      NMActiveConnection *ac;
      GtkWidget          *row_btn;
      GtkWidget          *hbox;
      GtkWidget          *vbox;
      GtkWidget          *icon;
      GtkWidget          *title;
      GtkWidget          *sub;
      GtkWidget          *badge;
      const gchar        *uuid;
      const gchar        *id;
      const gchar        *sub_text;
      gboolean            is_wg;

      if (!is_vpn_connection (conn))
        continue;

      vpn_count++;
      uuid = nm_connection_get_uuid (conn);
      id = nm_connection_get_id (conn);
      ac = find_active_vpn (self->client, uuid);
      is_wg = g_strcmp0 (nm_connection_get_connection_type (conn), "wireguard") == 0;

      if (ac != NULL)
        sub_text = nm_active_connection_get_state (ac) == NM_ACTIVE_CONNECTION_STATE_ACTIVATED
                   ? _("Connected")
                   : _("Connecting…");
      else
        sub_text = is_wg ? _("WireGuard") : _("VPN");

      row_btn = gtk_button_new ();
      gtk_button_set_relief (GTK_BUTTON (row_btn), GTK_RELIEF_NONE);
      gtk_style_context_add_class (gtk_widget_get_style_context (row_btn), "qs-list-row");
      g_object_set_data_full (G_OBJECT (row_btn), "qs-vpn-uuid", g_strdup (uuid), g_free);
      g_signal_connect (row_btn, "clicked", G_CALLBACK (on_vpn_row_clicked), self);

      hbox = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 10);
      gtk_container_add (GTK_CONTAINER (row_btn), hbox);

      icon = gtk_image_new_from_icon_name ("network-vpn-symbolic", GTK_ICON_SIZE_BUTTON);
      gtk_box_pack_start (GTK_BOX (hbox), icon, FALSE, FALSE, 0);

      vbox = gtk_box_new (GTK_ORIENTATION_VERTICAL, 1);
      title = gtk_label_new (id != NULL ? id : _("VPN"));
      gtk_label_set_xalign (GTK_LABEL (title), 0.0);
      gtk_label_set_ellipsize (GTK_LABEL (title), PANGO_ELLIPSIZE_END);
      gtk_box_pack_start (GTK_BOX (vbox), title, FALSE, FALSE, 0);

      sub = gtk_label_new (sub_text);
      gtk_label_set_xalign (GTK_LABEL (sub), 0.0);
      gtk_style_context_add_class (gtk_widget_get_style_context (sub), "shopno-qs-row-subtitle");
      gtk_box_pack_start (GTK_BOX (vbox), sub, FALSE, FALSE, 0);
      gtk_box_pack_start (GTK_BOX (hbox), vbox, TRUE, TRUE, 0);

      if (ac != NULL)
        {
          badge = gtk_image_new_from_icon_name ("object-select-symbolic", GTK_ICON_SIZE_MENU);
          gtk_box_pack_end (GTK_BOX (hbox), badge, FALSE, FALSE, 0);
        }

      gtk_box_pack_start (GTK_BOX (self->list), row_btn, FALSE, FALSE, 0);
    }

  gtk_widget_show_all (self->list);

  if (self->status_label != NULL)
    {
      if (vpn_count == 0)
        {
          gtk_label_set_text (GTK_LABEL (self->status_label),
                              _("No VPN profiles configured in NetworkManager."));
          gtk_widget_show (self->status_label);
        }
      else
        {
          gtk_widget_hide (self->status_label);
        }
    }
}

static void
on_vpn_main_clicked (VpnFeature *self)
{
  vpn_toggle_uuid (self, self->last_uuid);
}

static void
on_vpn_details_clicked (VpnFeature *self)
{
  vpn_refresh (self);
  shopno_qs_window_show_page (self->window, "vpn");
}

static void
on_client_ready (GObject      *source,
                 GAsyncResult *res,
                 gpointer      user_data)
{
  VpnFeature *self = user_data;
  GError     *error = NULL;
  NMClient   *client;

  client = nm_client_new_finish (res, &error);
  if (error != NULL)
    {
      if (!g_error_matches (error, G_IO_ERROR, G_IO_ERROR_CANCELLED))
        shopno_qs_tile_set_available (SHOPNO_QS_TILE (self->tile), FALSE, error->message);
      g_error_free (error);
      return;
    }

  self->client = client;
  g_signal_connect_swapped (client, "connection-added", G_CALLBACK (vpn_refresh), self);
  g_signal_connect_swapped (client, "connection-removed", G_CALLBACK (vpn_refresh), self);
  g_signal_connect_swapped (client, "active-connection-added", G_CALLBACK (vpn_refresh), self);
  g_signal_connect_swapped (client, "active-connection-removed", G_CALLBACK (vpn_refresh), self);
  g_signal_connect_swapped (client, "notify::active-connections", G_CALLBACK (vpn_refresh), self);
  vpn_refresh (self);
}

static void
vpn_teardown (VpnFeature *self)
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
  self->list = NULL;
  self->status_label = NULL;
}

static void
vpn_free (gpointer data)
{
  VpnFeature *self = data;
  vpn_teardown (self);
  g_free (self->last_uuid);
  g_free (self);
}

void
win11_qs_vpn_attach (ShopnoQsWindow *window)
{
  VpnFeature *self = g_new0 (VpnFeature, 1);
  GtkWidget  *page;
  GtkWidget  *manage_btn;

  self->window = window;
  self->cancellable = g_cancellable_new ();
  g_object_set_data_full (G_OBJECT (window), "win11-qs-vpn", self, vpn_free);

  self->tile = shopno_qs_tile_new ("network-vpn-symbolic", _("VPN"), TRUE);
  g_signal_connect_swapped (self->tile, "destroy", G_CALLBACK (vpn_teardown), self);
  g_signal_connect_swapped (self->tile, "clicked", G_CALLBACK (on_vpn_main_clicked), self);
  g_signal_connect_swapped (self->tile, "details-clicked", G_CALLBACK (on_vpn_details_clicked), self);
  shopno_qs_window_add_tile (window, WIN11_QS_TILE_VPN, self->tile);

  page = gtk_box_new (GTK_ORIENTATION_VERTICAL, 8);
  self->list = gtk_box_new (GTK_ORIENTATION_VERTICAL, 4);
  gtk_box_pack_start (GTK_BOX (page), self->list, FALSE, FALSE, 0);

  self->status_label = gtk_label_new (_("Loading VPN profiles…"));
  gtk_label_set_line_wrap (GTK_LABEL (self->status_label), TRUE);
  gtk_label_set_xalign (GTK_LABEL (self->status_label), 0.0);
  gtk_style_context_add_class (gtk_widget_get_style_context (self->status_label), "shopno-qs-dim");
  gtk_box_pack_start (GTK_BOX (page), self->status_label, FALSE, FALSE, 0);

  if (g_find_program_in_path ("nm-connection-editor") != NULL)
    {
      manage_btn = gtk_button_new_with_label (_("Manage VPN connections"));
      gtk_button_set_relief (GTK_BUTTON (manage_btn), GTK_RELIEF_NONE);
      gtk_style_context_add_class (gtk_widget_get_style_context (manage_btn), "shopno-qs-page-link");
      g_signal_connect (manage_btn, "clicked", G_CALLBACK (on_manage_vpn_clicked), self);
      gtk_box_pack_start (GTK_BOX (page), manage_btn, FALSE, FALSE, 0);
    }

  gtk_widget_show_all (page);
  shopno_qs_window_add_page (window, "vpn", _("VPN"), page);

  nm_client_new_async (self->cancellable, on_client_ready, self);
}
