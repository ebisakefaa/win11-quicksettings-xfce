# win11-quicksettings-xfce

A Windows 11 24H2-style Quick Settings plugin for the Xfce panel (`libwin11-quicksettings.so`).

## Features

- **Quick toggles & sliders:** Provides quick access to Wi-Fi, Bluetooth, VPN, power, brightness, and volume controls.
- **MPRIS media bar:** Displays the active media player's title, artist, and playback controls.
- **Fixed popup width:** Caps MPRIS title and artist label widths with end ellipsization (`...`) so long track names never stretch the popup window.

## Build & Install

Requires `meson`, `ninja`, and the GTK3 / Xfce panel development packages. Because `xfce4-panel` loads plugins from the system plugin directory, configure Meson with `/usr` and the matching architecture `libdir`:

```sh
meson setup build --prefix=/usr --libdir=lib/x86_64-linux-gnu
ninja -C build
sudo ninja -C build install
```

If `build/` already exists with a different prefix, reconfigure it instead:

```sh
meson setup --reconfigure build --prefix=/usr --libdir=lib/x86_64-linux-gnu
ninja -C build
sudo ninja -C build install
```

## Reloading

Restart the Xfce panel so it loads the updated plugin:

```sh
xfce4-panel -r
```
