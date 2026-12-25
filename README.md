<div align="center">

<img src="settings/angland-settings.png" width="112" alt="">

# Angland

**An Apple-like island for the Linux desktop.**

One small pill at the top of your screen. It opens when you need it and steps aside when you don't.

[Install](#install) · [Use it](#use-it) · [Keybinds](#keybinds) · [Settings](#settings) · [Help](#help)

<img src="docs/images/hero.png" width="100%" alt="The music player open at the top of the desktop">

</div>

## Why

The Dynamic Island on the iPhone turned a hole in the screen into the nicest part of the phone. I wanted that on my desk,
the way Apple might do it on a MacBook: quiet, smooth, one shape that changes instead of windows that pop up.

I also wanted to find out what Claude can do. This is what it got me.

*Norden Sherpa*

## What it does

<img src="docs/images/states.png" width="100%" alt="The clock, the volume, and the player with quiet and loud music">

- **Music.** Artwork, title, time and controls. The bars move with the sound: white when it is quiet, green when it plays,
  red when it gets loud.
- **Volume and brightness.** The pill shows the change, then goes back to the time.
- **Control Center.** Wi-Fi, Bluetooth, Night Mode and sound, with sliders that stretch when you pull past the end.
- **Sound.** Choose the headphones, the speakers or the microphone with one click, and mute either.
- **Weather.** Now, the next hours and the whole week. Choose your city in Settings > Weather, then click the cloud.
- **Notifications.** A small card at the top right, and a page with the ones you missed. A click goes to the app, and Glance marks the workspace where something waits. If you run
  mako, dunst or swaync, they keep the job until you stop them.
- **Tools.** One swipe from the clock: calendar, weather, timer, wallpaper, Control Center and settings.
- **Wallpaper.** Pick a picture and it spreads out from the pill. It shows `~/Wallpaper`, or the folder you choose in Settings >
  Appearance, and needs `awww`.
- **Calendar.** Click the date in Control Center. Connect Google, iCloud or Outlook in Settings > Calendars to see your events.
- **Devices.** The pill opens for a moment when headphones, a controller or a USB device connects, with its battery if it tells one.
  Another icon for a device: Settings > Devices. `angland device all` shows them all.
- **Timer and stopwatch.** A drop falls out of the pill and becomes the timer. While it runs it rests beside the pill as a small ball.
- **Camera and microphone dots.** Green while an app uses the camera, orange while it listens, red while you are muted.
  `angland mic` mutes the microphone.
- **Music in the pill.** While something plays, the cover stands beside the time and the date. Glance shows the
  bars. A click opens the player.
- **Liquid Glass.** The edges bend and split the light of whatever is behind them. It needs Hyprland with the hyprglass
  plugin and one line in your config, which Settings gives you. Without it you get a clean blur.
- **Out of the way.** Push the pill up to hide it. Rest the pointer at the top edge and it drops back in.
- **Fullscreen.** Films and games get the screen to themselves; a ringing timer still comes through.
- **Every monitor.** The island is where you work; the others show the time. Settings > Position can make them all the same.
- **Light.** No browser and no script engine. At rest it uses 0 % CPU and about 30 MB of memory.

**On the way:** battery and charging.

> [!NOTE]
> Angland is young. It is built and tested on Arch Linux with Hyprland and an NVIDIA card; other setups may need work.

## Install

On Arch Linux, get what it needs:

```bash
sudo pacman -S --needed git base-devel cmake ninja wayland libglvnd vulkan-headers vulkan-icd-loader pipewire \
  freetype2 harfbuzz fontconfig libxkbcommon systemd-libs dbus curl libutf8proc \
  qt6-base qt6-declarative qt6-wayland inter-font
```

Then build it. This takes a few minutes, installs into `~/.local`, and never asks for your password:

```bash
git clone https://github.com/Angthebender/angland.git
cd angland
./install.sh
```

Start it:

```bash
angland
```

To start it every time you log in:

```bash
systemctl --user enable --now angland
```

<details>
<summary>Update or remove</summary>

```bash
git pull && ./install.sh     # update, then: angland quit && angland
./install.sh --uninstall     # remove; your settings stay
```
</details>

## Use it

| Do this | To |
| --- | --- |
| Click the pill | Open the music player |
| Right-click the pill | Open Control Center |
| Scroll on the pill | Change the volume |
| Middle-click the pill | Mute the sound |
| Drag it left or right | Switch between the clock, the tools and Glance, your own page |
| Drag it up | Hide it |
| Click again, or press <kbd>Esc</kbd> | Close what is open |

## Keybinds

Use **Settings > Keybinds**: click an action and press the keys. They work while Angland runs and never touch your config.
If you would rather write them yourself:

Every page is also a command, so any key can open it. For Hyprland:

<table><tr><th>hyprland.lua</th><th>hyprland.conf</th></tr><tr><td>

```lua
hl.bind("SUPER + SHIFT + M", hl.dsp.exec_cmd("angland music"))
hl.bind("SUPER + SHIFT + C", hl.dsp.exec_cmd("angland controls"))
hl.bind("SUPER + SHIFT + F", hl.dsp.exec_cmd("angland toggle"))
```

</td><td>

```ini
bind = SUPER SHIFT, M, exec, angland music
bind = SUPER SHIFT, C, exec, angland controls
bind = SUPER SHIFT, F, exec, angland toggle
```

</td></tr></table>

`angland help` lists all commands.

## Settings

<img src="docs/images/settings.png" width="100%" alt="The settings window">

Open **Angland Settings** from your launcher, or run `angland settings`. Changes show right away. They are stored in
`~/.config/angland/config.json`, which you can edit by hand too.

## Help

- **It does not start.** Run `angland run` to see its messages.
- **No blur behind the pill.** Turn on blur in Hyprland's `decoration` settings.
- **Graphics trouble.** Angland picks OpenGL on NVIDIA and Vulkan elsewhere. Try the other one with
  `ANGLAND_GFX_BACKEND=gles angland run` or `vulkan`.
- **Liked songs from Spotify.** `angland-spotify-setup` adds the heart button through Spicetify; `--remove` takes it out.
- **Something else?** [Open an issue](https://github.com/Angthebender/angland/issues). To help build it, read
  [CONTRIBUTING.md](CONTRIBUTING.md).

## License

Made by [Norden Sherpa](https://github.com/Angthebender). Free software under
the [GPL-3.0](LICENSE). See the [acknowledgements](ACKNOWLEDGEMENTS.md) for the open-source work inside it.

<sub>Not made or endorsed by Apple. Dynamic Island, iPhone and MacBook are trademarks of Apple Inc.</sub>
