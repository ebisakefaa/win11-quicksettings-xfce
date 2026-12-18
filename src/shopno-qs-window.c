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

#include "config.h"

#include <string.h>

#include <glib/gi18n-lib.h>

#include "shopno-qs-features.h"
#include "shopno-qs-window.h"

/* Width of the flyout at 100% scale, as on Windows 11 */
#define WINDOW_WIDTH 372
#define TILE_COLUMNS 3

/* Detail pages grow up to this height, then scroll */
#define PAGE_MAX_HEIGHT 560

/* Space kept between the flyout and the edges of the work area */
#define EDGE_GAP 12

#define PAGE_SCROLL_KEY "shopno-qs-page-scroll"
#define PAGE_HEADER_KEY "shopno-qs-page-header"

#define TILE_ID_KEY "shopno-qs-tile-id"
#define TILE_ABSENT_KEY "shopno-qs-tile-absent"
#define TILE_INDEX_KEY  "win11-qs-tile-index"
#define TILE_COVER_KEY  "win11-qs-tile-cover"
#define TILE_BADGE_KEY  "win11-qs-tile-badge"
#define TILE_PAGE_STEP_DEFAULT 182

/* Window roles, matched by the picom rules shipped in extras/picom */
#define ROLE_PLAIN "win11-quicksettings"
#define ROLE_BLUR  "win11-quicksettings-blur"

/* The pointer is often still grabbed by the panel button when the flyout
 * maps, so retry the seat grab a few times before giving up */
#define GRAB_RETRY_INTERVAL 50
#define GRAB_MAX_RETRIES    10

enum
{
  PROP_0,
  PROP_SETTINGS,
  PROP_EDIT_MODE,
  N_PROPERTIES
};

struct _ShopnoQsWindow
{
  GtkWindow         __parent__;

  ShopnoQsSettings *settings;

  GtkWidget        *frame;
  GtkWidget        *stack;
  GtkWidget        *main_page;
  GtkWidget        *edit_bar;
  GtkWidget        *swatch_blue;
  GtkWidget        *swatch_orange;
  GtkWidget        *swatch_gtk;
  GtkWidget        *tiles_row;
  GtkWidget        *tiles_scroll;
  GtkWidget        *tiles;
  GtkWidget        *pager_box;
  GtkWidget        *pager_up;
  GtkWidget        *pager_dots;
  GtkWidget        *pager_down;
  gboolean          edit_mode;
  gint              tile_count;
  gint              tile_row_step;
  gint              current_page;
  guint             pager_idle_id;
  GtkWidget        *sliders;
  GtkWidget        *footer;
  GtkWidget        *footer_start;
  GtkWidget        *footer_end;

  gboolean          grab_input;
  GdkSeat          *grab_seat;
  guint             grab_retry_id;
  guint             grab_retries;

  /* The edge next to the panel stays put when the height changes: the
   * bottom edge for a panel below, the top edge otherwise */
  gboolean          anchored;
  gint              anchor_x;
  gint              anchor_y;
  gboolean          grow_up;
  gint              placed_height;
};

static GParamSpec *properties[N_PROPERTIES];

G_DEFINE_TYPE (ShopnoQsWindow, shopno_qs_window, GTK_TYPE_WINDOW)



static void
shopno_qs_window_load_css (GdkScreen *screen)
{
  static gboolean  loaded = FALSE;
  GtkCssProvider  *provider;

  if (loaded)
    return;

  provider = gtk_css_provider_new ();
  gtk_css_provider_load_from_resource (provider, "/io/github/ebisakefaa/win11quicksettings/win11-quicksettings.css");
  gtk_style_context_add_provider_for_screen (screen,
                                             GTK_STYLE_PROVIDER (provider),
                                             GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
  g_object_unref (provider);

  loaded = TRUE;
}



static void
shopno_qs_window_update_visual (ShopnoQsWindow *self)
{
  GtkWidget       *widget = GTK_WIDGET (self);
  GdkScreen       *screen = gtk_widget_get_screen (widget);
  GdkVisual       *rgba_visual = gdk_screen_get_rgba_visual (screen);
  GtkStyleContext *context = gtk_widget_get_style_context (widget);
  gboolean         composited = rgba_visual != NULL && gdk_screen_is_composited (screen);
  GdkVisual       *visual = composited ? rgba_visual : gdk_screen_get_system_visual (screen);

  /* The visual can only change while unrealized */
  if (visual != gtk_widget_get_visual (widget))
    {
      if (gtk_widget_get_realized (widget))
        gtk_widget_unrealize (widget);
      gtk_widget_set_visual (widget, visual);
    }

  gtk_widget_set_app_paintable (widget, composited);

  if (composited)
    gtk_style_context_add_class (context, "composited");
  else
    gtk_style_context_remove_class (context, "composited");
}



/* Windows 11 lightens hovered items in both light and dark mode, which a
 * single rule based on theme colors cannot do. Tell the CSS which one the
 * theme is. */
static void
shopno_qs_window_style_updated (GtkWidget *widget)
{
  GtkStyleContext *context = gtk_widget_get_style_context (widget);
  GdkRGBA          bg;
  gboolean         dark = FALSE;

  GTK_WIDGET_CLASS (shopno_qs_window_parent_class)->style_updated (widget);

  if (gtk_style_context_lookup_color (context, "theme_bg_color", &bg))
    dark = 0.2126 * bg.red + 0.7152 * bg.green + 0.0722 * bg.blue < 0.5;

  /* Changing a class updates the style again, so only change it when needed */
  if (dark != gtk_style_context_has_class (context, "dark"))
    {
      if (dark)
        gtk_style_context_add_class (context, "dark");
      else
        gtk_style_context_remove_class (context, "dark");
    }
}



static void
shopno_qs_window_update_blur (ShopnoQsWindow *self)
{
  GtkStyleContext *context = gtk_widget_get_style_context (GTK_WIDGET (self));
  gboolean         blur = shopno_qs_settings_get_enable_blur (self->settings);

  /* With blur on, picom draws the blur, shadow and rounded corners.
   * Otherwise the window manager's compositor draws the shadow. */
  gtk_window_set_role (GTK_WINDOW (self), blur ? ROLE_BLUR : ROLE_PLAIN);

  if (blur)
    gtk_style_context_add_class (context, "blur");
  else
    gtk_style_context_remove_class (context, "blur");
}



/* Hidden tiles leave no gap: the flow box moves the others up */

static const GtkTargetEntry tile_drag_targets[] =
{
  { (gchar *) "text/x-win11-qs-tile", GTK_TARGET_SAME_APP, 0 }
};

static void shopno_qs_window_update_hidden_tiles (ShopnoQsWindow *self);
static void shopno_qs_window_queue_pager_update  (ShopnoQsWindow *self);


static void
shopno_qs_window_update_accent (ShopnoQsWindow *self)
{
  GtkStyleContext *ctx = gtk_widget_get_style_context (GTK_WIDGET (self));
  const gchar     *accent = shopno_qs_settings_get_accent_color (self->settings);

  gtk_style_context_remove_class (ctx, "accent-orange");
  gtk_style_context_remove_class (ctx, "accent-gtk");

  if (g_strcmp0 (accent, SHOPNO_QS_ACCENT_ORANGE) == 0)
    gtk_style_context_add_class (ctx, "accent-orange");
  else if (g_strcmp0 (accent, SHOPNO_QS_ACCENT_GTK) == 0)
    gtk_style_context_add_class (ctx, "accent-gtk");

  if (self->swatch_blue != NULL)
    {
      GtkStyleContext *cb = gtk_widget_get_style_context (self->swatch_blue);
      GtkStyleContext *co = gtk_widget_get_style_context (self->swatch_orange);
      GtkStyleContext *cg = gtk_widget_get_style_context (self->swatch_gtk);

      gtk_style_context_remove_class (cb, "active");
      gtk_style_context_remove_class (co, "active");
      gtk_style_context_remove_class (cg, "active");

      if (g_strcmp0 (accent, SHOPNO_QS_ACCENT_ORANGE) == 0)
        gtk_style_context_add_class (co, "active");
      else if (g_strcmp0 (accent, SHOPNO_QS_ACCENT_GTK) == 0)
        gtk_style_context_add_class (cg, "active");
      else
        gtk_style_context_add_class (cb, "active");
    }
}


static gint
shopno_qs_window_find_in_order (const gchar * const *order,
                                const gchar         *id)
{
  if (order == NULL || id == NULL)
    return -1;
  for (gint i = 0; order[i] != NULL; i++)
    if (g_strcmp0 (order[i], id) == 0)
      return i;
  return -1;
}


static gint
shopno_qs_window_tile_sort (GtkFlowBoxChild *a,
                            GtkFlowBoxChild *b,
                            gpointer         user_data)
{
  ShopnoQsWindow      *self = SHOPNO_QS_WINDOW (user_data);
  const gchar * const *order = shopno_qs_settings_get_tile_order (self->settings);
  const gchar         *id_a = g_object_get_data (G_OBJECT (a), TILE_ID_KEY);
  const gchar         *id_b = g_object_get_data (G_OBJECT (b), TILE_ID_KEY);
  gint                 pos_a = shopno_qs_window_find_in_order (order, id_a);
  gint                 pos_b = shopno_qs_window_find_in_order (order, id_b);
  gint                 idx_a;
  gint                 idx_b;

  if (pos_a >= 0 && pos_b >= 0)
    return pos_a - pos_b;
  if (pos_a >= 0)
    return -1;
  if (pos_b >= 0)
    return 1;

  idx_a = GPOINTER_TO_INT (g_object_get_data (G_OBJECT (a), TILE_INDEX_KEY));
  idx_b = GPOINTER_TO_INT (g_object_get_data (G_OBJECT (b), TILE_INDEX_KEY));
  return idx_a - idx_b;
}


static void
shopno_qs_window_update_tile_order (ShopnoQsWindow *self)
{
  gtk_flow_box_invalidate_sort (GTK_FLOW_BOX (self->tiles));
  shopno_qs_window_queue_pager_update (self);
}


static void
shopno_qs_window_scroll_to_page (ShopnoQsWindow *self,
                                 gint            page)
{
  GtkAdjustment *vadj = gtk_scrolled_window_get_vadjustment (GTK_SCROLLED_WINDOW (self->tiles_scroll));
  gdouble        upper = gtk_adjustment_get_upper (vadj);
  gdouble        psize = gtk_adjustment_get_page_size (vadj);
  gdouble        max_val = MAX (0.0, upper - psize);
  gdouble        step = (self->tile_row_step > 0) ? (2.0 * self->tile_row_step) : TILE_PAGE_STEP_DEFAULT;
  gdouble        target = CLAMP ((gdouble) page * step, 0.0, max_val);

  gtk_adjustment_set_value (vadj, target);
}


static void
shopno_qs_window_pager_dot_clicked (GtkWidget      *dot,
                                    ShopnoQsWindow *self)
{
  gint page = GPOINTER_TO_INT (g_object_get_data (G_OBJECT (dot), "qs-page-index"));
  shopno_qs_window_scroll_to_page (self, page);
}


static void
shopno_qs_window_pager_up_clicked (ShopnoQsWindow *self)
{
  if (self->current_page > 0)
    shopno_qs_window_scroll_to_page (self, self->current_page - 1);
}


static void
shopno_qs_window_pager_down_clicked (ShopnoQsWindow *self)
{
  shopno_qs_window_scroll_to_page (self, self->current_page + 1);
}


static gboolean
shopno_qs_window_update_pager_idle (gpointer user_data)
{
  ShopnoQsWindow *self = SHOPNO_QS_WINDOW (user_data);
  GtkAdjustment  *vadj;
  gint            visible_count = 0;
  gint            first_h = 0;
  gint            row_spacing;
  gint            n_rows;
  gint            n_pages;
  gint            page_size_target;
  gint            current_max;
  gint            current_page = 0;
  gint            idx = 0;
  gdouble         val, upper, psize;
  GList          *dot_children;
  gint            dot_count;

  self->pager_idle_id = 0;

  if (self->tiles == NULL || self->tiles_scroll == NULL || self->pager_box == NULL)
    return G_SOURCE_REMOVE;

  for (gint i = 0; ; i++)
    {
      GtkFlowBoxChild *child = gtk_flow_box_get_child_at_index (GTK_FLOW_BOX (self->tiles), i);
      if (child == NULL)
        break;
      if (!gtk_widget_get_visible (GTK_WIDGET (child)))
        continue;
      if (first_h == 0)
        gtk_widget_get_preferred_height (GTK_WIDGET (child), NULL, &first_h);
      visible_count++;
    }

  if (first_h <= 0)
    first_h = 84;

  row_spacing = (gint) gtk_flow_box_get_row_spacing (GTK_FLOW_BOX (self->tiles));
  self->tile_row_step = first_h + row_spacing;
  page_size_target = 2 * first_h + row_spacing;
  current_max = gtk_scrolled_window_get_max_content_height (GTK_SCROLLED_WINDOW (self->tiles_scroll));
  if (current_max != page_size_target)
    gtk_scrolled_window_set_max_content_height (GTK_SCROLLED_WINDOW (self->tiles_scroll), page_size_target);

  n_rows = (visible_count + TILE_COLUMNS - 1) / TILE_COLUMNS;
  n_pages = (n_rows + 1) / 2;

  if (n_pages <= 1)
    {
      self->current_page = 0;
      gtk_widget_hide (self->pager_box);
      return G_SOURCE_REMOVE;
    }

  gtk_widget_show (self->pager_box);

  dot_children = gtk_container_get_children (GTK_CONTAINER (self->pager_dots));
  dot_count = (gint) g_list_length (dot_children);
  if (dot_count != n_pages)
    {
      for (GList *l = dot_children; l != NULL; l = l->next)
        gtk_widget_destroy (GTK_WIDGET (l->data));
      g_list_free (dot_children);

      for (gint p = 0; p < n_pages; p++)
        {
          GtkWidget *dot = gtk_button_new ();
          gtk_button_set_relief (GTK_BUTTON (dot), GTK_RELIEF_NONE);
          gtk_widget_set_can_focus (dot, FALSE);
          gtk_widget_set_halign (dot, GTK_ALIGN_CENTER);
          gtk_style_context_add_class (gtk_widget_get_style_context (dot), "qs-pager-dot");
          g_object_set_data (G_OBJECT (dot), "qs-page-index", GINT_TO_POINTER (p));
          g_signal_connect (dot, "clicked", G_CALLBACK (shopno_qs_window_pager_dot_clicked), self);
          gtk_box_pack_start (GTK_BOX (self->pager_dots), dot, FALSE, FALSE, 0);
          gtk_widget_show (dot);
        }
      dot_children = gtk_container_get_children (GTK_CONTAINER (self->pager_dots));
    }

  vadj = gtk_scrolled_window_get_vadjustment (GTK_SCROLLED_WINDOW (self->tiles_scroll));
  val = gtk_adjustment_get_value (vadj);
  upper = gtk_adjustment_get_upper (vadj);
  psize = gtk_adjustment_get_page_size (vadj);

  if (self->tile_row_step > 0)
    {
      gdouble step = 2.0 * self->tile_row_step;
      if (psize > 0.0 && upper > psize && val >= upper - psize - 4.0)
        current_page = n_pages - 1;
      else
        current_page = CLAMP ((gint) ((val + step * 0.45) / step), 0, n_pages - 1);
    }

  self->current_page = current_page;

  for (GList *l = dot_children; l != NULL; l = l->next, idx++)
    {
      GtkStyleContext *ctx = gtk_widget_get_style_context (GTK_WIDGET (l->data));
      if (idx == current_page)
        gtk_style_context_add_class (ctx, "active");
      else
        gtk_style_context_remove_class (ctx, "active");
    }
  g_list_free (dot_children);

  gtk_widget_set_sensitive (self->pager_up, current_page > 0);
  gtk_widget_set_sensitive (self->pager_down, current_page < n_pages - 1);

  return G_SOURCE_REMOVE;
}


static void
shopno_qs_window_queue_pager_update (ShopnoQsWindow *self)
{
  if (self->pager_idle_id == 0)
    self->pager_idle_id = g_idle_add (shopno_qs_window_update_pager_idle, self);
}


static void
shopno_qs_window_accent_clicked (GtkWidget      *button,
                                 ShopnoQsWindow *self)
{
  const gchar *accent = g_object_get_data (G_OBJECT (button), "qs-accent-id");
  shopno_qs_settings_set_accent_color (self->settings, accent);
}


static void
shopno_qs_window_reset_layout (ShopnoQsWindow *self)
{
  const gchar *empty[] = { NULL };
  g_object_set (self->settings,
                "hidden-tiles", empty,
                "tile-order", empty,
                NULL);
}


static void
shopno_qs_window_edit_done_clicked (ShopnoQsWindow *self)
{
  shopno_qs_window_set_edit_mode (self, FALSE);
}


static void
shopno_qs_window_tile_cover_clicked (GtkWidget      *cover,
                                     ShopnoQsWindow *self)
{
  const gchar *id;
  gboolean     hidden;

  if (!self->edit_mode)
    return;

  id = g_object_get_data (G_OBJECT (cover), TILE_ID_KEY);
  if (id == NULL)
    return;

  hidden = shopno_qs_settings_is_tile_hidden (self->settings, id);
  shopno_qs_settings_set_tile_hidden (self->settings, id, !hidden);
}


static void
shopno_qs_window_tile_drag_data_get (GtkWidget        *widget,
                                     GdkDragContext   *context,
                                     GtkSelectionData *data,
                                     guint             info,
                                     guint             time,
                                     gpointer          user_data)
{
  const gchar *id = g_object_get_data (G_OBJECT (widget), TILE_ID_KEY);

  if (id != NULL)
    gtk_selection_data_set (data,
                            gtk_selection_data_get_target (data),
                            8,
                            (const guchar *) id,
                            (gint) strlen (id) + 1);
}


static gboolean
shopno_qs_window_tile_drag_motion (GtkWidget      *widget,
                                   GdkDragContext *context,
                                   gint            x,
                                   gint            y,
                                   guint           time,
                                   gpointer        user_data)
{
  GtkWidget *child = GTK_WIDGET (user_data);
  gtk_style_context_add_class (gtk_widget_get_style_context (child), "qs-tile-drag-hover");
  gdk_drag_status (context, GDK_ACTION_MOVE, time);
  return TRUE;
}


static void
shopno_qs_window_tile_drag_leave (GtkWidget      *widget,
                                  GdkDragContext *context,
                                  guint           time,
                                  gpointer        user_data)
{
  GtkWidget *child = GTK_WIDGET (user_data);
  gtk_style_context_remove_class (gtk_widget_get_style_context (child), "qs-tile-drag-hover");
}


static void
shopno_qs_window_tile_drag_data_received (GtkWidget        *widget,
                                          GdkDragContext   *context,
                                          gint              x,
                                          gint              y,
                                          GtkSelectionData *data,
                                          guint             info,
                                          guint             time,
                                          gpointer          user_data)
{
  ShopnoQsWindow *self = SHOPNO_QS_WINDOW (user_data);
  const guchar   *raw = gtk_selection_data_get_data (data);
  gint            len = gtk_selection_data_get_length (data);
  const gchar    *dst_id = g_object_get_data (G_OBJECT (widget), TILE_ID_KEY);
  gchar          *src_id = NULL;
  GPtrArray      *order = NULL;
  gint            src_idx = -1;
  gint            dst_idx = -1;
  gboolean        ok = FALSE;

  if (raw == NULL || len <= 0 || dst_id == NULL)
    {
      gtk_drag_finish (context, FALSE, FALSE, time);
      return;
    }

  src_id = g_strndup ((const gchar *) raw, (gsize) len);
  if (*src_id == '\0' || g_strcmp0 (src_id, dst_id) == 0)
    {
      g_free (src_id);
      gtk_drag_finish (context, FALSE, FALSE, time);
      return;
    }

  order = g_ptr_array_new ();
  for (gint i = 0; ; i++)
    {
      GtkFlowBoxChild *child = gtk_flow_box_get_child_at_index (GTK_FLOW_BOX (self->tiles), i);
      const gchar     *id;

      if (child == NULL)
        break;
      id = g_object_get_data (G_OBJECT (child), TILE_ID_KEY);
      if (id == NULL)
        continue;
      if (g_strcmp0 (id, src_id) == 0)
        src_idx = (gint) order->len;
      if (g_strcmp0 (id, dst_id) == 0)
        dst_idx = (gint) order->len;
      g_ptr_array_add (order, (gpointer) id);
    }

  if (src_idx >= 0 && dst_idx >= 0 && src_idx != dst_idx)
    {
      gpointer moved = g_ptr_array_index (order, src_idx);
      g_ptr_array_remove_index (order, src_idx);
      g_ptr_array_insert (order, dst_idx, moved);
      g_ptr_array_add (order, NULL);
      shopno_qs_settings_set_tile_order (self->settings, (const gchar * const *) order->pdata);
      ok = TRUE;
    }

  g_ptr_array_free (order, TRUE);
  g_free (src_id);
  gtk_drag_finish (context, ok, FALSE, time);
}


static void
shopno_qs_window_update_hidden_tiles (ShopnoQsWindow *self)
{
  GList *children = gtk_container_get_children (GTK_CONTAINER (self->tiles));

  for (GList *l = children; l != NULL; l = l->next)
    {
      GtkWidget       *child = GTK_WIDGET (l->data);
      const gchar     *id = g_object_get_data (G_OBJECT (child), TILE_ID_KEY);
      gboolean         absent = g_object_get_data (G_OBJECT (child), TILE_ABSENT_KEY) != NULL;
      gboolean         hidden = shopno_qs_settings_is_tile_hidden (self->settings, id);
      GtkWidget       *cover = g_object_get_data (G_OBJECT (child), TILE_COVER_KEY);
      GtkWidget       *badge = g_object_get_data (G_OBJECT (child), TILE_BADGE_KEY);
      GtkStyleContext *ctx = gtk_widget_get_style_context (child);

      if (self->edit_mode && hidden)
        gtk_style_context_add_class (ctx, "qs-tile-hidden-edit");
      else
        gtk_style_context_remove_class (ctx, "qs-tile-hidden-edit");

      if (self->edit_mode)
        {
          gtk_widget_set_visible (child, !absent);
          if (cover != NULL)
            gtk_widget_set_visible (cover, TRUE);
          if (badge != NULL)
            gtk_image_set_from_icon_name (GTK_IMAGE (badge),
                                          hidden ? "list-add-symbolic" : "view-conceal-symbolic",
                                          GTK_ICON_SIZE_MENU);
        }
      else
        {
          gtk_widget_set_visible (child, !absent && !hidden);
          if (cover != NULL)
            gtk_widget_set_visible (cover, FALSE);
        }
    }

  g_list_free (children);
  shopno_qs_window_queue_pager_update (self);
}



/*
 * Input grab
 */

static gboolean
shopno_qs_window_try_grab (gpointer data)
{
  ShopnoQsWindow *self = SHOPNO_QS_WINDOW (data);
  GdkWindow      *window = gtk_widget_get_window (GTK_WIDGET (self));
  GdkSeat        *seat;

  seat = gdk_display_get_default_seat (gtk_widget_get_display (GTK_WIDGET (self)));

  /* owner_events is TRUE so widgets of this process, including the panel
   * button, keep receiving their own events while the flyout is open */
  if (gdk_seat_grab (seat, window, GDK_SEAT_CAPABILITY_ALL, TRUE,
                     NULL, NULL, NULL, NULL) == GDK_GRAB_SUCCESS)
    {
      self->grab_seat = seat;
      self->grab_retry_id = 0;
      return G_SOURCE_REMOVE;
    }

  if (++self->grab_retries >= GRAB_MAX_RETRIES)
    {
      g_warning ("Failed to grab input, the flyout will close on focus loss only");
      self->grab_retry_id = 0;
      return G_SOURCE_REMOVE;
    }

  return G_SOURCE_CONTINUE;
}



static void
shopno_qs_window_ungrab (ShopnoQsWindow *self)
{
  if (self->grab_retry_id != 0)
    {
      g_source_remove (self->grab_retry_id);
      self->grab_retry_id = 0;
    }

  if (self->grab_seat != NULL)
    {
      gdk_seat_ungrab (self->grab_seat);
      self->grab_seat = NULL;
    }
}



/*
 * Placement
 */

static void
shopno_qs_window_get_workarea (ShopnoQsWindow *self,
                               GdkRectangle   *workarea)
{
  GdkDisplay *display = gtk_widget_get_display (GTK_WIDGET (self));
  GdkMonitor *monitor = gdk_display_get_monitor_at_point (display, self->anchor_x, self->anchor_y);

  if (monitor != NULL)
    gdk_monitor_get_workarea (monitor, workarea);
  else
    *workarea = (GdkRectangle) { 0, 0, G_MAXINT / 2, G_MAXINT / 2 };
}



static void
shopno_qs_window_place (ShopnoQsWindow *self,
                        gint            height)
{
  GdkRectangle workarea;
  gint         y;

  if (!self->anchored)
    return;

  shopno_qs_window_get_workarea (self, &workarea);

  gint max_y = workarea.y + workarea.height - EDGE_GAP - height;
  if (self->grow_up)
    y = MIN (self->anchor_y - height, max_y);
  else
    y = MIN (self->anchor_y, max_y);

  y = MAX (y, workarea.y + EDGE_GAP);

  self->placed_height = height;
  gtk_window_move (GTK_WINDOW (self), self->anchor_x, y);
}



/* The room a detail page has on the side away from the panel */
static gint
shopno_qs_window_page_room (ShopnoQsWindow *self)
{
  GdkRectangle workarea;
  gint         footer = gtk_widget_get_allocated_height (self->footer);

  if (!self->anchored)
    return PAGE_MAX_HEIGHT;

  shopno_qs_window_get_workarea (self, &workarea);

  if (self->grow_up)
    return self->anchor_y - workarea.y - EDGE_GAP - footer;

  return workarea.y + workarea.height - EDGE_GAP - self->anchor_y - footer;
}



/*
 * GtkWidget
 */

static void
shopno_qs_window_size_allocate (GtkWidget     *widget,
                                GtkAllocation *allocation)
{
  ShopnoQsWindow *self = SHOPNO_QS_WINDOW (widget);

  GTK_WIDGET_CLASS (shopno_qs_window_parent_class)->size_allocate (widget, allocation);

  /* A detail page or a wrapped label changed the height */
  if (gtk_widget_get_visible (widget) && allocation->height != self->placed_height)
    shopno_qs_window_place (self, allocation->height);
}

static gboolean
shopno_qs_window_map_event (GtkWidget   *widget,
                            GdkEventAny *event)
{
  ShopnoQsWindow *self = SHOPNO_QS_WINDOW (widget);

  /* xfwm4 maps a window again where it last was, ignoring a move made
   * while it was hidden, so place it again now that it is shown */
  shopno_qs_window_place (self, gtk_widget_get_allocated_height (widget));

  if (self->grab_input)
    {
      self->grab_retries = 0;
      if (shopno_qs_window_try_grab (self) == G_SOURCE_CONTINUE)
        self->grab_retry_id = g_timeout_add (GRAB_RETRY_INTERVAL, shopno_qs_window_try_grab, self);
    }

  if (GTK_WIDGET_CLASS (shopno_qs_window_parent_class)->map_event != NULL)
    return GTK_WIDGET_CLASS (shopno_qs_window_parent_class)->map_event (widget, event);

  return GDK_EVENT_PROPAGATE;
}



static void
shopno_qs_window_hide (GtkWidget *widget)
{
  ShopnoQsWindow *self = SHOPNO_QS_WINDOW (widget);

  shopno_qs_window_ungrab (self);

  GTK_WIDGET_CLASS (shopno_qs_window_parent_class)->hide (widget);
  shopno_qs_window_set_edit_mode (self, FALSE);

  /* Open on the main page next time, like Windows does */
  gtk_stack_set_visible_child_full (GTK_STACK (self->stack), "main", GTK_STACK_TRANSITION_TYPE_NONE);
}



static gboolean
shopno_qs_window_button_press_event (GtkWidget      *widget,
                                     GdkEventButton *event)
{
  ShopnoQsWindow *self = SHOPNO_QS_WINDOW (widget);
  GtkAllocation   alloc;
  gint            x, y;

  /* With the seat grabbed, clicks anywhere on screen arrive here. Close the
   * flyout when the click lands outside the visible frame. */
  gdk_window_get_origin (gtk_widget_get_window (widget), &x, &y);
  gtk_widget_get_allocation (self->frame, &alloc);
  x += alloc.x;
  y += alloc.y;

  if (event->x_root < x || event->x_root >= x + alloc.width
      || event->y_root < y || event->y_root >= y + alloc.height)
    {
      gtk_widget_hide (widget);
      return GDK_EVENT_STOP;
    }

  if (GTK_WIDGET_CLASS (shopno_qs_window_parent_class)->button_press_event != NULL)
    return GTK_WIDGET_CLASS (shopno_qs_window_parent_class)->button_press_event (widget, event);

  return GDK_EVENT_PROPAGATE;
}



/* Back from a page to the tiles and sliders */
static void
shopno_qs_window_show_main (ShopnoQsWindow *self)
{
  gtk_stack_set_visible_child_full (GTK_STACK (self->stack), "main",
                                    GTK_STACK_TRANSITION_TYPE_SLIDE_RIGHT);
}



static gboolean
shopno_qs_window_key_press_event (GtkWidget   *widget,
                                  GdkEventKey *event)
{
  ShopnoQsWindow *self = SHOPNO_QS_WINDOW (widget);

  if (event->keyval == GDK_KEY_Escape)
    {
      /* Step back to the main page first, then close */
      if (g_strcmp0 (gtk_stack_get_visible_child_name (GTK_STACK (self->stack)), "main") != 0)
        shopno_qs_window_show_main (self);
      else if (self->edit_mode)
        shopno_qs_window_set_edit_mode (self, FALSE);
      else
        gtk_widget_hide (widget);

      return GDK_EVENT_STOP;
    }

  return GTK_WIDGET_CLASS (shopno_qs_window_parent_class)->key_press_event (widget, event);
}



/* xfwm4 does not give keyboard focus to menu-type windows; the seat grab
 * delivers the input instead. GTK would then draw the whole flyout in the
 * dimmed backdrop style of an unfocused window, which a menu never is. */
static gboolean
shopno_qs_window_window_state_event (GtkWidget           *widget,
                                     GdkEventWindowState *event)
{
  gboolean result = GTK_WIDGET_CLASS (shopno_qs_window_parent_class)->window_state_event (widget, event);

  gtk_widget_unset_state_flags (widget, GTK_STATE_FLAG_BACKDROP);

  return result;
}



static gboolean
shopno_qs_window_focus_out_event (GtkWidget     *widget,
                                  GdkEventFocus *event)
{
  ShopnoQsWindow *self = SHOPNO_QS_WINDOW (widget);

  /* Fallback for when the input grab failed */
  if (self->grab_input && self->grab_seat == NULL)
    gtk_widget_hide (widget);

  return GTK_WIDGET_CLASS (shopno_qs_window_parent_class)->focus_out_event (widget, event);
}



/*
 * GObject
 */

static void
shopno_qs_window_get_property (GObject    *object,
                               guint       prop_id,
                               GValue     *value,
                               GParamSpec *pspec)
{
  ShopnoQsWindow *self = SHOPNO_QS_WINDOW (object);

  switch (prop_id)
    {
    case PROP_EDIT_MODE:
      g_value_set_boolean (value, self->edit_mode);
      break;

    default:
      G_OBJECT_WARN_INVALID_PROPERTY_ID (object, prop_id, pspec);
      break;
    }
}



static void
shopno_qs_window_set_property (GObject      *object,
                               guint         prop_id,
                               const GValue *value,
                               GParamSpec   *pspec)
{
  ShopnoQsWindow *self = SHOPNO_QS_WINDOW (object);

  switch (prop_id)
    {
    case PROP_SETTINGS:
      self->settings = g_value_dup_object (value);
      break;

    case PROP_EDIT_MODE:
      shopno_qs_window_set_edit_mode (self, g_value_get_boolean (value));
      break;

    default:
      G_OBJECT_WARN_INVALID_PROPERTY_ID (object, prop_id, pspec);
      break;
    }
}



static void
shopno_qs_window_constructed (GObject *object)
{
  ShopnoQsWindow *self = SHOPNO_QS_WINDOW (object);

  G_OBJECT_CLASS (shopno_qs_window_parent_class)->constructed (object);

  if (self->settings == NULL)
    self->settings = shopno_qs_settings_new ();

  g_signal_connect_swapped (self->settings, "notify::enable-blur",
                            G_CALLBACK (shopno_qs_window_update_blur), self);
  g_signal_connect_swapped (self->settings, "notify::hidden-tiles",
                            G_CALLBACK (shopno_qs_window_update_hidden_tiles), self);
  g_signal_connect_swapped (self->settings, "notify::tile-order",
                            G_CALLBACK (shopno_qs_window_update_tile_order), self);
  g_signal_connect_swapped (self->settings, "notify::accent-color",
                            G_CALLBACK (shopno_qs_window_update_accent), self);
  gtk_flow_box_set_sort_func (GTK_FLOW_BOX (self->tiles), shopno_qs_window_tile_sort, self, NULL);
  shopno_qs_window_update_accent (self);
  shopno_qs_window_update_blur (self);

  shopno_qs_features_attach (self);
}



static void
shopno_qs_window_dispose (GObject *object)
{
  ShopnoQsWindow *self = SHOPNO_QS_WINDOW (object);

  shopno_qs_window_ungrab (self);

  if (self->pager_idle_id != 0)
    {
      g_source_remove (self->pager_idle_id);
      self->pager_idle_id = 0;
    }

  if (self->settings != NULL)
    {
      g_signal_handlers_disconnect_by_data (self->settings, self);
      g_clear_object (&self->settings);
    }

  G_OBJECT_CLASS (shopno_qs_window_parent_class)->dispose (object);
}



static void
shopno_qs_window_class_init (ShopnoQsWindowClass *klass)
{
  GObjectClass   *gobject_class = G_OBJECT_CLASS (klass);
  GtkWidgetClass *widget_class = GTK_WIDGET_CLASS (klass);

  gobject_class->get_property = shopno_qs_window_get_property;
  gobject_class->set_property = shopno_qs_window_set_property;
  gobject_class->constructed = shopno_qs_window_constructed;
  gobject_class->dispose = shopno_qs_window_dispose;

  widget_class->map_event = shopno_qs_window_map_event;
  widget_class->size_allocate = shopno_qs_window_size_allocate;
  widget_class->hide = shopno_qs_window_hide;
  widget_class->button_press_event = shopno_qs_window_button_press_event;
  widget_class->key_press_event = shopno_qs_window_key_press_event;
  widget_class->focus_out_event = shopno_qs_window_focus_out_event;
  widget_class->window_state_event = shopno_qs_window_window_state_event;
  widget_class->style_updated = shopno_qs_window_style_updated;

  properties[PROP_SETTINGS] =
    g_param_spec_object ("settings", NULL, NULL, SHOPNO_TYPE_QS_SETTINGS,
                         G_PARAM_WRITABLE | G_PARAM_CONSTRUCT_ONLY | G_PARAM_STATIC_STRINGS);

  properties[PROP_EDIT_MODE] =
    g_param_spec_boolean ("edit-mode", NULL, NULL, FALSE,
                          G_PARAM_READWRITE | G_PARAM_EXPLICIT_NOTIFY | G_PARAM_STATIC_STRINGS);

  g_object_class_install_properties (gobject_class, N_PROPERTIES, properties);
}



static void
shopno_qs_window_init (ShopnoQsWindow *self)
{
  GtkWindow *window = GTK_WINDOW (self);
  GtkWidget *footer;

  self->grab_input = TRUE;

  shopno_qs_window_load_css (gtk_widget_get_screen (GTK_WIDGET (self)));

  gtk_window_set_title (window, _("Quick Settings"));
  gtk_window_set_decorated (window, FALSE);
  gtk_window_set_resizable (window, FALSE);
  gtk_window_set_skip_taskbar_hint (window, TRUE);
  gtk_window_set_skip_pager_hint (window, TRUE);
  gtk_window_set_keep_above (window, TRUE);
  gtk_window_stick (window);
  /* Same type as Shopno Menu, which xfwm4 gives a regular menu shadow */
  gtk_window_set_type_hint (window, GDK_WINDOW_TYPE_HINT_MENU);
  gtk_widget_add_events (GTK_WIDGET (self), GDK_BUTTON_PRESS_MASK);
  gtk_style_context_add_class (gtk_widget_get_style_context (GTK_WIDGET (self)), "shopno-qs-window");

  shopno_qs_window_update_visual (self);

  self->frame = gtk_box_new (GTK_ORIENTATION_VERTICAL, 0);
  gtk_widget_set_size_request (self->frame, WINDOW_WIDTH, -1);
  gtk_style_context_add_class (gtk_widget_get_style_context (self->frame), "shopno-qs-frame");
  gtk_container_add (GTK_CONTAINER (self), self->frame);

  /* The main page and the detail pages share the space above the footer */
  self->stack = gtk_stack_new ();
  gtk_stack_set_transition_duration (GTK_STACK (self->stack), 150);
  gtk_stack_set_vhomogeneous (GTK_STACK (self->stack), FALSE);
  /* The window moves to keep its anchored edge in place whenever its
   * height changes, so change it once rather than on every frame */
  gtk_stack_set_interpolate_size (GTK_STACK (self->stack), FALSE);
  gtk_box_pack_start (GTK_BOX (self->frame), self->stack, TRUE, TRUE, 0);

  self->main_page = gtk_box_new (GTK_ORIENTATION_VERTICAL, 0);
  gtk_style_context_add_class (gtk_widget_get_style_context (self->main_page), "shopno-qs-main");
  gtk_stack_add_named (GTK_STACK (self->stack), self->main_page, "main");

  /* Quick action tiles, three to a row. A flow box reflows when tiles
   * are hidden. */
  {
    GtkWidget     *edit_label;
    GtkWidget     *spacer;
    GtkWidget     *reset_btn;
    GtkWidget     *done_btn;
    GtkAdjustment *vadj;

    self->edit_bar = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_style_context_add_class (gtk_widget_get_style_context (self->edit_bar), "qs-edit-bar");
    edit_label = gtk_label_new (_("Edit layout"));
    gtk_style_context_add_class (gtk_widget_get_style_context (edit_label), "qs-edit-bar-label");
    gtk_widget_set_tooltip_text (self->edit_bar, _("Drag tiles to reorder. Click a tile to hide or show it."));
    gtk_box_pack_start (GTK_BOX (self->edit_bar), edit_label, FALSE, FALSE, 0);

    spacer = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_set_hexpand (spacer, TRUE);
    gtk_box_pack_start (GTK_BOX (self->edit_bar), spacer, TRUE, TRUE, 0);

    self->swatch_blue = gtk_button_new ();
    gtk_widget_set_tooltip_text (self->swatch_blue, _("Windows 11 Blue"));
    gtk_widget_set_valign (self->swatch_blue, GTK_ALIGN_CENTER);
    gtk_style_context_add_class (gtk_widget_get_style_context (self->swatch_blue), "qs-accent-swatch");
    gtk_style_context_add_class (gtk_widget_get_style_context (self->swatch_blue), "blue");
    g_object_set_data (G_OBJECT (self->swatch_blue), "qs-accent-id", (gpointer) SHOPNO_QS_ACCENT_WIN11_BLUE);
    g_signal_connect (self->swatch_blue, "clicked", G_CALLBACK (shopno_qs_window_accent_clicked), self);
    gtk_box_pack_start (GTK_BOX (self->edit_bar), self->swatch_blue, FALSE, FALSE, 0);

    self->swatch_orange = gtk_button_new ();
    gtk_widget_set_tooltip_text (self->swatch_orange, _("Orange (#e95420)"));
    gtk_widget_set_valign (self->swatch_orange, GTK_ALIGN_CENTER);
    gtk_style_context_add_class (gtk_widget_get_style_context (self->swatch_orange), "qs-accent-swatch");
    gtk_style_context_add_class (gtk_widget_get_style_context (self->swatch_orange), "orange");
    g_object_set_data (G_OBJECT (self->swatch_orange), "qs-accent-id", (gpointer) SHOPNO_QS_ACCENT_ORANGE);
    g_signal_connect (self->swatch_orange, "clicked", G_CALLBACK (shopno_qs_window_accent_clicked), self);
    gtk_box_pack_start (GTK_BOX (self->edit_bar), self->swatch_orange, FALSE, FALSE, 0);

    self->swatch_gtk = gtk_button_new ();
    gtk_widget_set_tooltip_text (self->swatch_gtk, _("GTK Theme Accent"));
    gtk_widget_set_valign (self->swatch_gtk, GTK_ALIGN_CENTER);
    gtk_style_context_add_class (gtk_widget_get_style_context (self->swatch_gtk), "qs-accent-swatch");
    gtk_style_context_add_class (gtk_widget_get_style_context (self->swatch_gtk), "gtk");
    g_object_set_data (G_OBJECT (self->swatch_gtk), "qs-accent-id", (gpointer) SHOPNO_QS_ACCENT_GTK);
    g_signal_connect (self->swatch_gtk, "clicked", G_CALLBACK (shopno_qs_window_accent_clicked), self);
    gtk_box_pack_start (GTK_BOX (self->edit_bar), self->swatch_gtk, FALSE, FALSE, 0);

    reset_btn = gtk_button_new_with_label (_("Reset"));
    gtk_button_set_relief (GTK_BUTTON (reset_btn), GTK_RELIEF_NONE);
    gtk_widget_set_tooltip_text (reset_btn, _("Restore default tile order and visibility"));
    gtk_style_context_add_class (gtk_widget_get_style_context (reset_btn), "qs-edit-btn");
    g_signal_connect_swapped (reset_btn, "clicked", G_CALLBACK (shopno_qs_window_reset_layout), self);
    gtk_box_pack_start (GTK_BOX (self->edit_bar), reset_btn, FALSE, FALSE, 0);

    done_btn = gtk_button_new_with_label (_("Done"));
    gtk_style_context_add_class (gtk_widget_get_style_context (done_btn), "qs-edit-btn");
    gtk_style_context_add_class (gtk_widget_get_style_context (done_btn), "suggested-action");
    g_signal_connect_swapped (done_btn, "clicked", G_CALLBACK (shopno_qs_window_edit_done_clicked), self);
    gtk_box_pack_start (GTK_BOX (self->edit_bar), done_btn, FALSE, FALSE, 0);

    gtk_widget_show_all (self->edit_bar);
    gtk_widget_set_no_show_all (self->edit_bar, TRUE);
    gtk_widget_hide (self->edit_bar);
    gtk_box_pack_start (GTK_BOX (self->main_page), self->edit_bar, FALSE, FALSE, 0);

    self->tiles_row = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_box_pack_start (GTK_BOX (self->main_page), self->tiles_row, FALSE, FALSE, 0);

    self->tiles_scroll = gtk_scrolled_window_new (NULL, NULL);
    gtk_scrolled_window_set_policy (GTK_SCROLLED_WINDOW (self->tiles_scroll), GTK_POLICY_NEVER, GTK_POLICY_EXTERNAL);
    gtk_scrolled_window_set_shadow_type (GTK_SCROLLED_WINDOW (self->tiles_scroll), GTK_SHADOW_NONE);
    gtk_scrolled_window_set_propagate_natural_height (GTK_SCROLLED_WINDOW (self->tiles_scroll), TRUE);
    gtk_scrolled_window_set_max_content_height (GTK_SCROLLED_WINDOW (self->tiles_scroll), TILE_PAGE_STEP_DEFAULT);
    gtk_box_pack_start (GTK_BOX (self->tiles_row), self->tiles_scroll, TRUE, TRUE, 0);

    self->tiles = gtk_flow_box_new ();
    gtk_flow_box_set_homogeneous (GTK_FLOW_BOX (self->tiles), TRUE);
    gtk_flow_box_set_min_children_per_line (GTK_FLOW_BOX (self->tiles), TILE_COLUMNS);
    gtk_flow_box_set_max_children_per_line (GTK_FLOW_BOX (self->tiles), TILE_COLUMNS);
    gtk_flow_box_set_selection_mode (GTK_FLOW_BOX (self->tiles), GTK_SELECTION_NONE);
    gtk_flow_box_set_activate_on_single_click (GTK_FLOW_BOX (self->tiles), FALSE);
    gtk_flow_box_set_column_spacing (GTK_FLOW_BOX (self->tiles), 12);
    gtk_flow_box_set_row_spacing (GTK_FLOW_BOX (self->tiles), 14);
    gtk_style_context_add_class (gtk_widget_get_style_context (self->tiles), "shopno-qs-tiles");
    gtk_container_add (GTK_CONTAINER (self->tiles_scroll), self->tiles);

    vadj = gtk_scrolled_window_get_vadjustment (GTK_SCROLLED_WINDOW (self->tiles_scroll));
    g_signal_connect_swapped (vadj, "value-changed", G_CALLBACK (shopno_qs_window_queue_pager_update), self);
    g_signal_connect_swapped (vadj, "changed", G_CALLBACK (shopno_qs_window_queue_pager_update), self);

    self->pager_box = gtk_box_new (GTK_ORIENTATION_VERTICAL, 2);
    gtk_widget_set_valign (self->pager_box, GTK_ALIGN_CENTER);
    gtk_style_context_add_class (gtk_widget_get_style_context (self->pager_box), "qs-pager");

    self->pager_up = gtk_button_new_from_icon_name ("pan-up-symbolic", GTK_ICON_SIZE_MENU);
    gtk_button_set_relief (GTK_BUTTON (self->pager_up), GTK_RELIEF_NONE);
    gtk_widget_set_can_focus (self->pager_up, FALSE);
    gtk_style_context_add_class (gtk_widget_get_style_context (self->pager_up), "qs-pager-arrow");
    g_signal_connect_swapped (self->pager_up, "clicked", G_CALLBACK (shopno_qs_window_pager_up_clicked), self);
    gtk_box_pack_start (GTK_BOX (self->pager_box), self->pager_up, FALSE, FALSE, 0);

    self->pager_dots = gtk_box_new (GTK_ORIENTATION_VERTICAL, 2);
    gtk_box_pack_start (GTK_BOX (self->pager_box), self->pager_dots, FALSE, FALSE, 0);

    self->pager_down = gtk_button_new_from_icon_name ("pan-down-symbolic", GTK_ICON_SIZE_MENU);
    gtk_button_set_relief (GTK_BUTTON (self->pager_down), GTK_RELIEF_NONE);
    gtk_widget_set_can_focus (self->pager_down, FALSE);
    gtk_style_context_add_class (gtk_widget_get_style_context (self->pager_down), "qs-pager-arrow");
    g_signal_connect_swapped (self->pager_down, "clicked", G_CALLBACK (shopno_qs_window_pager_down_clicked), self);
    gtk_box_pack_start (GTK_BOX (self->pager_box), self->pager_down, FALSE, FALSE, 0);

    gtk_widget_show_all (self->pager_box);
    gtk_widget_set_no_show_all (self->pager_box, TRUE);
    gtk_widget_hide (self->pager_box);
    gtk_box_pack_start (GTK_BOX (self->tiles_row), self->pager_box, FALSE, FALSE, 0);
  }

  self->sliders = gtk_box_new (GTK_ORIENTATION_VERTICAL, 0);
  gtk_style_context_add_class (gtk_widget_get_style_context (self->sliders), "shopno-qs-sliders");
  gtk_box_pack_start (GTK_BOX (self->main_page), self->sliders, FALSE, FALSE, 0);

  /* Footer band: battery on the left, settings on the right */
  footer = self->footer = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 0);
  gtk_style_context_add_class (gtk_widget_get_style_context (footer), "shopno-qs-footer");
  gtk_box_pack_end (GTK_BOX (self->frame), footer, FALSE, FALSE, 0);

  self->footer_start = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 4);
  gtk_box_pack_start (GTK_BOX (footer), self->footer_start, FALSE, FALSE, 0);
  self->footer_end = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 4);
  gtk_box_pack_end (GTK_BOX (footer), self->footer_end, FALSE, FALSE, 0);

  gtk_widget_show_all (self->frame);
}



GtkWidget *
shopno_qs_window_new (ShopnoQsSettings *settings)
{
  return g_object_new (SHOPNO_TYPE_QS_WINDOW, "settings", settings, NULL);
}



void
shopno_qs_window_popup (ShopnoQsWindow *window,
                        gint            x,
                        gint            y,
                        gboolean        grow_up)
{
  GtkRequisition size;

  g_return_if_fail (SHOPNO_IS_QS_WINDOW (window));

  /* The compositor may have been toggled since the last popup */
  if (!gtk_widget_get_visible (GTK_WIDGET (window)))
    shopno_qs_window_update_visual (window);

  window->anchored = TRUE;
  window->anchor_x = x;
  window->anchor_y = y;
  window->grow_up = grow_up;

  gtk_widget_get_preferred_size (GTK_WIDGET (window), NULL, &size);
  shopno_qs_window_place (window, size.height);

  gtk_window_present_with_time (GTK_WINDOW (window), gtk_get_current_event_time ());
}



/* Disabling the grab is only meant for the preview tool, so that a flyout
 * opened on a developer's desktop does not capture all input */
void
shopno_qs_window_set_grab_input (ShopnoQsWindow *window,
                                 gboolean        grab_input)
{
  g_return_if_fail (SHOPNO_IS_QS_WINDOW (window));

  window->grab_input = grab_input;
}



void
shopno_qs_window_add_tile (ShopnoQsWindow *window,
                           const gchar    *id,
                           GtkWidget      *tile)
{
  GtkWidget *child;
  GtkWidget *overlay;
  GtkWidget *cover;
  GtkWidget *badge;

  g_return_if_fail (SHOPNO_IS_QS_WINDOW (window));
  g_return_if_fail (id != NULL);

  child = gtk_flow_box_child_new ();
  gtk_widget_set_can_focus (child, FALSE);
  g_object_set_data_full (G_OBJECT (child), TILE_ID_KEY, g_strdup (id), g_free);
  g_object_set_data (G_OBJECT (child), TILE_INDEX_KEY, GINT_TO_POINTER (window->tile_count++));

  overlay = gtk_overlay_new ();
  gtk_container_add (GTK_CONTAINER (overlay), tile);
  gtk_widget_show (overlay);

  cover = gtk_button_new ();
  gtk_button_set_relief (GTK_BUTTON (cover), GTK_RELIEF_NONE);
  gtk_widget_set_can_focus (cover, FALSE);
  gtk_widget_set_halign (cover, GTK_ALIGN_FILL);
  gtk_widget_set_valign (cover, GTK_ALIGN_FILL);
  gtk_widget_set_tooltip_text (cover, _("Drag to reorder · Click to hide or show"));
  gtk_style_context_add_class (gtk_widget_get_style_context (cover), "qs-tile-edit-cover");
  g_object_set_data_full (G_OBJECT (cover), TILE_ID_KEY, g_strdup (id), g_free);

  badge = gtk_image_new_from_icon_name ("view-conceal-symbolic", GTK_ICON_SIZE_MENU);
  gtk_widget_set_halign (badge, GTK_ALIGN_END);
  gtk_widget_set_valign (badge, GTK_ALIGN_START);
  gtk_style_context_add_class (gtk_widget_get_style_context (badge), "qs-tile-edit-badge");
  gtk_container_add (GTK_CONTAINER (cover), badge);
  gtk_widget_show (badge);

  gtk_drag_source_set (cover, GDK_BUTTON1_MASK, tile_drag_targets, G_N_ELEMENTS (tile_drag_targets), GDK_ACTION_MOVE);
  gtk_drag_dest_set (cover, GTK_DEST_DEFAULT_ALL, tile_drag_targets, G_N_ELEMENTS (tile_drag_targets), GDK_ACTION_MOVE);
  g_signal_connect (cover, "clicked", G_CALLBACK (shopno_qs_window_tile_cover_clicked), window);
  g_signal_connect (cover, "drag-data-get", G_CALLBACK (shopno_qs_window_tile_drag_data_get), window);
  g_signal_connect (cover, "drag-motion", G_CALLBACK (shopno_qs_window_tile_drag_motion), child);
  g_signal_connect (cover, "drag-leave", G_CALLBACK (shopno_qs_window_tile_drag_leave), child);
  g_signal_connect (cover, "drag-data-received", G_CALLBACK (shopno_qs_window_tile_drag_data_received), window);

  gtk_widget_set_no_show_all (cover, TRUE);
  gtk_widget_hide (cover);
  gtk_overlay_add_overlay (GTK_OVERLAY (overlay), cover);

  g_object_set_data (G_OBJECT (child), TILE_COVER_KEY, cover);
  g_object_set_data (G_OBJECT (child), TILE_BADGE_KEY, badge);

  gtk_container_add (GTK_CONTAINER (child), overlay);
  gtk_widget_show (child);
  gtk_widget_set_no_show_all (child, TRUE);
  gtk_container_add (GTK_CONTAINER (window->tiles), child);

  shopno_qs_window_update_hidden_tiles (window);
}



void
shopno_qs_window_set_tile_present (ShopnoQsWindow *window,
                                   GtkWidget      *tile,
                                   gboolean        present)
{
  GtkWidget *child;

  g_return_if_fail (SHOPNO_IS_QS_WINDOW (window));
  g_return_if_fail (GTK_IS_WIDGET (tile));

  child = gtk_widget_get_parent (tile);
  if (child != NULL && GTK_IS_OVERLAY (child))
    child = gtk_widget_get_parent (child);
  g_return_if_fail (child != NULL && gtk_widget_get_parent (child) == window->tiles);

  g_object_set_data (G_OBJECT (child), TILE_ABSENT_KEY, present ? NULL : GINT_TO_POINTER (TRUE));
  shopno_qs_window_update_hidden_tiles (window);
}



void
shopno_qs_window_add_slider (ShopnoQsWindow *window,
                             GtkWidget      *slider)
{
  g_return_if_fail (SHOPNO_IS_QS_WINDOW (window));

  gtk_box_pack_start (GTK_BOX (window->sliders), slider, FALSE, FALSE, 0);
}



void
shopno_qs_window_add_footer (ShopnoQsWindow *window,
                             GtkWidget      *widget,
                             gboolean        end)
{
  g_return_if_fail (SHOPNO_IS_QS_WINDOW (window));

  if (end)
    gtk_box_pack_end (GTK_BOX (window->footer_end), widget, FALSE, FALSE, 0);
  else
    gtk_box_pack_start (GTK_BOX (window->footer_start), widget, FALSE, FALSE, 0);
}



void
shopno_qs_window_add_page (ShopnoQsWindow *window,
                           const gchar    *name,
                           const gchar    *title,
                           GtkWidget      *content)
{
  GtkWidget *page;
  GtkWidget *header;
  GtkWidget *button;
  GtkWidget *label;
  GtkWidget *scroll;

  g_return_if_fail (SHOPNO_IS_QS_WINDOW (window));
  g_return_if_fail (g_strcmp0 (name, "main") != 0);

  page = gtk_box_new (GTK_ORIENTATION_VERTICAL, 0);
  gtk_style_context_add_class (gtk_widget_get_style_context (page), "shopno-qs-page");

  header = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 8);
  gtk_style_context_add_class (gtk_widget_get_style_context (header), "shopno-qs-page-header");
  gtk_box_pack_start (GTK_BOX (page), header, FALSE, FALSE, 0);

  button = gtk_button_new_from_icon_name ("pan-start-symbolic", GTK_ICON_SIZE_BUTTON);
  gtk_button_set_relief (GTK_BUTTON (button), GTK_RELIEF_NONE);
  gtk_widget_set_tooltip_text (button, _("Back"));
  g_signal_connect_swapped (button, "clicked", G_CALLBACK (shopno_qs_window_show_main), window);
  gtk_box_pack_start (GTK_BOX (header), button, FALSE, FALSE, 0);

  label = gtk_label_new (title);
  gtk_label_set_xalign (GTK_LABEL (label), 0.0);
  gtk_style_context_add_class (gtk_widget_get_style_context (label), "shopno-qs-page-title");
  gtk_box_pack_start (GTK_BOX (header), label, TRUE, TRUE, 0);

  scroll = gtk_scrolled_window_new (NULL, NULL);
  gtk_scrolled_window_set_policy (GTK_SCROLLED_WINDOW (scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
  gtk_scrolled_window_set_propagate_natural_height (GTK_SCROLLED_WINDOW (scroll), TRUE);
  gtk_scrolled_window_set_max_content_height (GTK_SCROLLED_WINDOW (scroll), PAGE_MAX_HEIGHT);
  gtk_container_add (GTK_CONTAINER (scroll), content);
  gtk_box_pack_start (GTK_BOX (page), scroll, TRUE, TRUE, 0);

  g_object_set_data (G_OBJECT (page), PAGE_SCROLL_KEY, scroll);
  g_object_set_data (G_OBJECT (page), PAGE_HEADER_KEY, header);

  gtk_widget_show_all (page);
  gtk_stack_add_named (GTK_STACK (window->stack), page, name);
}



void
shopno_qs_window_set_media_widget (ShopnoQsWindow *window,
                                   GtkWidget      *widget)
{
  g_return_if_fail (SHOPNO_IS_QS_WINDOW (window));
  g_return_if_fail (GTK_IS_WIDGET (widget));

  gtk_box_pack_start (GTK_BOX (window->main_page), widget, FALSE, FALSE, 0);
  gtk_box_reorder_child (GTK_BOX (window->main_page), widget, 0);
}



void
shopno_qs_window_show_page (ShopnoQsWindow *window,
                            const gchar    *name)
{
  GtkWidget *page;
  GtkWidget *scroll;
  gint       header;
  gint       room;

  g_return_if_fail (SHOPNO_IS_QS_WINDOW (window));

  page = gtk_stack_get_child_by_name (GTK_STACK (window->stack), name);
  g_return_if_fail (page != NULL);

  /* Never shorter than the main page, so the flyout does not shrink */
  gtk_widget_set_size_request (page, -1, gtk_widget_get_allocated_height (window->main_page));

  /* Grow up to the room left on the screen, then scroll */
  scroll = g_object_get_data (G_OBJECT (page), PAGE_SCROLL_KEY);
  gtk_widget_get_preferred_height (g_object_get_data (G_OBJECT (page), PAGE_HEADER_KEY), NULL, &header);
  room = shopno_qs_window_page_room (window) - header - 24;
  gtk_scrolled_window_set_max_content_height (GTK_SCROLLED_WINDOW (scroll),
                                              CLAMP (room, 120, PAGE_MAX_HEIGHT));

  gtk_stack_set_visible_child_full (GTK_STACK (window->stack), name,
                                    GTK_STACK_TRANSITION_TYPE_SLIDE_LEFT);
}



ShopnoQsSettings *
shopno_qs_window_get_settings (ShopnoQsWindow *window)
{
  g_return_val_if_fail (SHOPNO_IS_QS_WINDOW (window), NULL);

  return window->settings;
}


gboolean
shopno_qs_window_get_edit_mode (ShopnoQsWindow *window)
{
  g_return_val_if_fail (SHOPNO_IS_QS_WINDOW (window), FALSE);

  return window->edit_mode;
}



void
shopno_qs_window_set_edit_mode (ShopnoQsWindow *window,
                                gboolean        edit_mode)
{
  g_return_if_fail (SHOPNO_IS_QS_WINDOW (window));

  edit_mode = !!edit_mode;
  if (window->edit_mode == edit_mode)
    return;

  window->edit_mode = edit_mode;
  if (window->edit_bar != NULL)
    gtk_widget_set_visible (window->edit_bar, edit_mode);
  if (edit_mode)
    shopno_qs_window_show_main (window);
  shopno_qs_window_update_hidden_tiles (window);
  g_object_notify_by_pspec (G_OBJECT (window), properties[PROP_EDIT_MODE]);
}
