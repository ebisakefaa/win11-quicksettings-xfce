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

#include "shopno-qs-settings.h"

enum
{
  PROP_0,
  PROP_ENABLE_BLUR,
  PROP_NIGHT_LIGHT,
  PROP_NIGHT_LIGHT_TEMPERATURE,
  PROP_HIDDEN_TILES,
  PROP_ACCENT_COLOR,
  PROP_TILE_ORDER,
  N_PROPERTIES
};

struct _ShopnoQsSettings
{
  GObject  __parent__;

  gboolean enable_blur;
  gboolean night_light;
  guint    night_light_temperature;
  gchar  **hidden_tiles;
  gchar    *accent_color;
  gchar   **tile_order;
};

static GParamSpec *properties[N_PROPERTIES];

G_DEFINE_TYPE (ShopnoQsSettings, shopno_qs_settings, G_TYPE_OBJECT)


static const gchar *
normalize_accent_color (const gchar *accent)
{
  if (g_strcmp0 (accent, SHOPNO_QS_ACCENT_ORANGE) == 0)
    return SHOPNO_QS_ACCENT_ORANGE;
  if (g_strcmp0 (accent, SHOPNO_QS_ACCENT_GTK) == 0)
    return SHOPNO_QS_ACCENT_GTK;
  return SHOPNO_QS_ACCENT_WIN11_BLUE;
}



static void
shopno_qs_settings_get_property (GObject    *object,
                                 guint       prop_id,
                                 GValue     *value,
                                 GParamSpec *pspec)
{
  ShopnoQsSettings *self = SHOPNO_QS_SETTINGS (object);

  switch (prop_id)
    {
    case PROP_ENABLE_BLUR:
      g_value_set_boolean (value, self->enable_blur);
      break;

    case PROP_NIGHT_LIGHT:
      g_value_set_boolean (value, self->night_light);
      break;

    case PROP_NIGHT_LIGHT_TEMPERATURE:
      g_value_set_uint (value, self->night_light_temperature);
      break;

    case PROP_HIDDEN_TILES:
      g_value_set_boxed (value, self->hidden_tiles);
      break;

    case PROP_ACCENT_COLOR:
      g_value_set_string (value, self->accent_color);
      break;

    case PROP_TILE_ORDER:
      g_value_set_boxed (value, self->tile_order);
      break;

    default:
      G_OBJECT_WARN_INVALID_PROPERTY_ID (object, prop_id, pspec);
      break;
    }
}



static void
shopno_qs_settings_set_property (GObject      *object,
                                 guint         prop_id,
                                 const GValue *value,
                                 GParamSpec   *pspec)
{
  ShopnoQsSettings *self = SHOPNO_QS_SETTINGS (object);
  gchar           **old;

  switch (prop_id)
    {
    case PROP_ENABLE_BLUR:
      if (self->enable_blur != g_value_get_boolean (value))
        {
          self->enable_blur = g_value_get_boolean (value);
          g_object_notify_by_pspec (object, pspec);
        }
      break;

    case PROP_NIGHT_LIGHT:
      if (self->night_light != g_value_get_boolean (value))
        {
          self->night_light = g_value_get_boolean (value);
          g_object_notify_by_pspec (object, pspec);
        }
      break;

    case PROP_NIGHT_LIGHT_TEMPERATURE:
      if (self->night_light_temperature != g_value_get_uint (value))
        {
          self->night_light_temperature = g_value_get_uint (value);
          g_object_notify_by_pspec (object, pspec);
        }
      break;

    case PROP_HIDDEN_TILES:
      /* The new list may be made of the old one's strings */
      old = self->hidden_tiles;
      self->hidden_tiles = g_value_dup_boxed (value);
      g_strfreev (old);
      if (self->hidden_tiles == NULL)
        self->hidden_tiles = g_new0 (gchar *, 1);
      g_object_notify_by_pspec (object, pspec);
      break;

    case PROP_ACCENT_COLOR:
      {
        const gchar *next = normalize_accent_color (g_value_get_string (value));
        if (g_strcmp0 (self->accent_color, next) != 0)
          {
            g_free (self->accent_color);
            self->accent_color = g_strdup (next);
            g_object_notify_by_pspec (object, pspec);
          }
      }
      break;

    case PROP_TILE_ORDER:
      old = self->tile_order;
      self->tile_order = g_value_dup_boxed (value);
      g_strfreev (old);
      if (self->tile_order == NULL)
        self->tile_order = g_new0 (gchar *, 1);
      g_object_notify_by_pspec (object, pspec);
      break;

    default:
      G_OBJECT_WARN_INVALID_PROPERTY_ID (object, prop_id, pspec);
      break;
    }
}



static void
shopno_qs_settings_finalize (GObject *object)
{
  g_strfreev (SHOPNO_QS_SETTINGS (object)->hidden_tiles);
  g_free (SHOPNO_QS_SETTINGS (object)->accent_color);
  g_strfreev (SHOPNO_QS_SETTINGS (object)->tile_order);

  G_OBJECT_CLASS (shopno_qs_settings_parent_class)->finalize (object);
}



static void
shopno_qs_settings_class_init (ShopnoQsSettingsClass *klass)
{
  GObjectClass *gobject_class = G_OBJECT_CLASS (klass);

  gobject_class->get_property = shopno_qs_settings_get_property;
  gobject_class->set_property = shopno_qs_settings_set_property;
  gobject_class->finalize = shopno_qs_settings_finalize;

  properties[PROP_ENABLE_BLUR] =
    g_param_spec_boolean ("enable-blur", NULL, NULL, FALSE,
                          G_PARAM_READWRITE | G_PARAM_EXPLICIT_NOTIFY | G_PARAM_STATIC_STRINGS);

  properties[PROP_NIGHT_LIGHT] =
    g_param_spec_boolean ("night-light", NULL, NULL, FALSE,
                          G_PARAM_READWRITE | G_PARAM_EXPLICIT_NOTIFY | G_PARAM_STATIC_STRINGS);

  properties[PROP_NIGHT_LIGHT_TEMPERATURE] =
    g_param_spec_uint ("night-light-temperature", NULL, NULL,
                       SHOPNO_QS_NIGHT_LIGHT_MIN, SHOPNO_QS_NIGHT_LIGHT_MAX,
                       SHOPNO_QS_NIGHT_LIGHT_DEFAULT,
                       G_PARAM_READWRITE | G_PARAM_EXPLICIT_NOTIFY | G_PARAM_STATIC_STRINGS);

  properties[PROP_HIDDEN_TILES] =
    g_param_spec_boxed ("hidden-tiles", NULL, NULL, G_TYPE_STRV,
                        G_PARAM_READWRITE | G_PARAM_EXPLICIT_NOTIFY | G_PARAM_STATIC_STRINGS);

  properties[PROP_ACCENT_COLOR] =
    g_param_spec_string ("accent-color", NULL, NULL,
                         SHOPNO_QS_ACCENT_WIN11_BLUE,
                         G_PARAM_READWRITE | G_PARAM_EXPLICIT_NOTIFY | G_PARAM_STATIC_STRINGS);

  properties[PROP_TILE_ORDER] =
    g_param_spec_boxed ("tile-order", NULL, NULL, G_TYPE_STRV,
                        G_PARAM_READWRITE | G_PARAM_EXPLICIT_NOTIFY | G_PARAM_STATIC_STRINGS);

  g_object_class_install_properties (gobject_class, N_PROPERTIES, properties);
}



static void
shopno_qs_settings_init (ShopnoQsSettings *self)
{
  self->night_light_temperature = SHOPNO_QS_NIGHT_LIGHT_DEFAULT;
  self->hidden_tiles = g_new0 (gchar *, 1);
  self->accent_color = g_strdup (SHOPNO_QS_ACCENT_WIN11_BLUE);
  self->tile_order = g_new0 (gchar *, 1);
}



ShopnoQsSettings *
shopno_qs_settings_new (void)
{
  return g_object_new (SHOPNO_TYPE_QS_SETTINGS, NULL);
}



gboolean
shopno_qs_settings_get_enable_blur (ShopnoQsSettings *settings)
{
  g_return_val_if_fail (SHOPNO_IS_QS_SETTINGS (settings), FALSE);

  return settings->enable_blur;
}



gboolean
shopno_qs_settings_get_night_light (ShopnoQsSettings *settings)
{
  g_return_val_if_fail (SHOPNO_IS_QS_SETTINGS (settings), FALSE);

  return settings->night_light;
}



void
shopno_qs_settings_set_night_light (ShopnoQsSettings *settings,
                                    gboolean          night_light)
{
  g_return_if_fail (SHOPNO_IS_QS_SETTINGS (settings));

  g_object_set (settings, "night-light", night_light, NULL);
}



guint
shopno_qs_settings_get_night_light_temperature (ShopnoQsSettings *settings)
{
  g_return_val_if_fail (SHOPNO_IS_QS_SETTINGS (settings), SHOPNO_QS_NIGHT_LIGHT_DEFAULT);

  return settings->night_light_temperature;
}



gboolean
shopno_qs_settings_is_tile_hidden (ShopnoQsSettings *settings,
                                   const gchar      *id)
{
  g_return_val_if_fail (SHOPNO_IS_QS_SETTINGS (settings), FALSE);

  return id != NULL && g_strv_contains ((const gchar * const *) settings->hidden_tiles, id);
}



/* Adds or removes one id in a string list property */
static void
shopno_qs_settings_set_in_list (ShopnoQsSettings  *settings,
                                const gchar       *property,
                                gchar            **current,
                                const gchar       *id,
                                gboolean           present)
{
  GPtrArray *list;

  if (g_strv_contains ((const gchar * const *) current, id) == present)
    return;

  list = g_ptr_array_new ();
  for (guint i = 0; current[i] != NULL; i++)
    if (g_strcmp0 (current[i], id) != 0)
      g_ptr_array_add (list, current[i]);
  if (present)
    g_ptr_array_add (list, (gpointer) id);
  g_ptr_array_add (list, NULL);

  g_object_set (settings, property, list->pdata, NULL);
  g_ptr_array_free (list, TRUE);
}



void
shopno_qs_settings_set_tile_hidden (ShopnoQsSettings *settings,
                                    const gchar      *id,
                                    gboolean          hidden)
{
  g_return_if_fail (SHOPNO_IS_QS_SETTINGS (settings));
  g_return_if_fail (id != NULL);

  shopno_qs_settings_set_in_list (settings, "hidden-tiles", settings->hidden_tiles, id, hidden);
}

const gchar *
shopno_qs_settings_get_accent_color (ShopnoQsSettings *settings)
{
  g_return_val_if_fail (SHOPNO_IS_QS_SETTINGS (settings), SHOPNO_QS_ACCENT_WIN11_BLUE);

  return settings->accent_color;
}


void
shopno_qs_settings_set_accent_color (ShopnoQsSettings *settings,
                                     const gchar      *accent)
{
  g_return_if_fail (SHOPNO_IS_QS_SETTINGS (settings));

  g_object_set (settings, "accent-color", accent, NULL);
}


const gchar * const *
shopno_qs_settings_get_tile_order (ShopnoQsSettings *settings)
{
  g_return_val_if_fail (SHOPNO_IS_QS_SETTINGS (settings), NULL);

  return (const gchar * const *) settings->tile_order;
}


void
shopno_qs_settings_set_tile_order (ShopnoQsSettings    *settings,
                                   const gchar * const *order)
{
  g_return_if_fail (SHOPNO_IS_QS_SETTINGS (settings));

  g_object_set (settings, "tile-order", (gpointer) order, NULL);
}
