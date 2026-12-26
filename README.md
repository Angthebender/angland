<div align="center">

<img src="settings/angland-settings.png" width="112" alt="">

# Angland

**An Apple-like island for the Linux desktop.**

One small pill at the top of your screen. It opens when you need it and steps aside when you don't.

[Features](#features) · [Install](#install) · [Use it](#use-it) · [Plugins](#plugins) · [Settings](#settings) · [Help](#help)

<a href="docs/images/angland.mp4"><img src="docs/images/demo.webp" width="100%" alt="Angland in motion: the pill drops in, the volume stretches like rubber, Activity lists the programs, and a click spreads a new wallpaper"></a>

[Watch the whole film](docs/images/angland.mp4) (36 seconds, with sound)

</div>

## Why

The Dynamic Island on the iPhone turned a hole in the screen into the nicest part of the phone. I wanted that on my desk,
the way Apple might do it on a MacBook: quiet, smooth, one shape that changes instead of windows that pop up.

I also wanted to find out what Claude can do. This is what it got me.

*Norden Sherpa*

## Features

### The pill

| | |
| --- | --- |
| <img src="docs/images/pill.webp" width="320" alt="The pill with the cover, the time and the date"> | **At rest.** The time and the date, with the cover while music plays. |
| <img src="docs/images/glance.webp" width="320" alt="Glance with processor and memory"> | **Glance.** Swipe left for a page you put together: processor, memory, workspaces, weather, volume, the bars of the music. |
| <img src="docs/images/tools.webp" width="320" alt="The tools: calendar, weather, timer, wallpaper, activity, controls and settings"> | **Tools.** Swipe right for everything else, one click away. |

### The pages

<table>
<tr>
<td width="50%" valign="top">
<img src="docs/images/music.webp" width="100%" alt="The player">

**Music**<br>Artwork, time and controls. The bars move with the sound: white when it is quiet, green when it plays, red when it gets loud.

</td>
<td width="50%" valign="top">
<img src="docs/images/controls.webp" width="100%" alt="Control Center">

**Control Center**<br>Wi-Fi, Bluetooth, Night Mode, silence and sound. The sliders stretch like rubber when you pull past the end.

</td>
</tr>
<tr>
<td width="50%" valign="top">
<img src="docs/images/calendar.webp" width="100%" alt="The calendar with the events of a day">

**Calendar**<br>Your Google, iCloud and Outlook calendars, and events of your own.

</td>
<td width="50%" valign="top">
<img src="docs/images/event.webp" width="100%" alt="Writing an event">

**New events**<br>Type “Dinner 7pm-9pm” and press Enter. It can repeat, and a click on another day moves it.

</td>
</tr>
<tr>
<td width="50%" valign="top">
<img src="docs/images/weather.webp" width="100%" alt="The weather page">

**Weather**<br>Now, the next hours and the whole week, for the city you choose.

</td>
<td width="50%" valign="top">
<img src="docs/images/wallpaper.webp" width="100%" alt="The wallpaper page">

**Wallpaper**<br>Pick a picture and it spreads out from the pill. Choose any folder you like. Needs <code>awww</code>.

</td>
</tr>
<tr>
<td width="50%" valign="top">
<img src="docs/images/sound.webp" width="100%" alt="The sound page">

**Sound and camera**<br>Choose the speakers, the microphone and the camera, and mute what should be quiet.

</td>
<td width="50%" valign="top">
<img src="docs/images/timer.webp" width="100%" alt="The timer">

**Timer and stopwatch**<br>A drop falls out of the pill and becomes the timer. While it runs, it rests beside the pill as a small ball.

</td>
</tr>
<tr>
<td width="50%" valign="top">
<img src="docs/images/activity.webp" width="100%" alt="The activity page">

**Activity**<br>What runs and what it takes, by processor or by memory, in percent or in GB. Quit what is stuck.

</td>
<td width="50%" valign="top">
<img src="docs/images/inbox.webp" width="100%" alt="The list of notifications">

**Notifications**<br>A small card at the top right, and a list of the ones you missed. They are kept in memory only and never written to the disk.

</td>
</tr>
<tr>
<td width="50%" valign="top">
<img src="docs/images/login.webp" width="100%" alt="Logging in to a college network">

**College and work Wi-Fi**<br>Networks that ask for an email and a password, and the sign-in pages of cafés and hotels.

</td>
<td width="50%" valign="top">
<img src="docs/images/bluetooth.webp" width="100%" alt="The Bluetooth page: headphones at 82 %, a game controller, and a keyboard and a phone to pair with">

**Bluetooth**<br>Connect, pair, forget and see the battery. It shows the code, and nothing pairs before you say yes. The pill tells you when headphones, a controller or a USB device arrives.

</td>
</tr>
</table>

### And the small things

- **Camera and microphone dots.** Green while an app uses the camera, orange while it listens, red while you are muted.
- **Out of the way.** Push the pill up to hide it. Rest the pointer at the top edge and it drops back in.
- **Fullscreen.** Films and games get the screen to themselves; a ringing timer still comes through.
- **Every monitor.** The island is where you work; the others show the time.
- **Liquid Glass.** The edges bend and split the light behind them. This needs Hyprland with the hyprglass plugin and one line in
  your config, which Settings gives you. Without it you get a clean blur.
- **Light.** No browser and no script engine. At rest it uses 0 % CPU and about 45 MB of memory.

### Polished in version 2

- **It stretches.** Pull the volume past its end and the bar gets longer and thinner, like rubber, then springs back.
- **It answers at once.** Glance shows a new volume or mute the moment you change it, not at the next refresh.
- **Silent means silent.** It hushes a timer that is already ringing; the alert stays on the screen.
- **It stays when you want it.** Open a page while a hidden pill is out for a timer, and it no longer slides away under your hand.
- **One after the other.** Two devices that connect together each get their turn, even while you hold the pill.
- **Any language.** Notifications in Chinese or Japanese wrap over the lines instead of being cut.
- **The right pointer.** An arrow over the pill and a text bar over the fields, whatever window is below.
- **Honest numbers.** A timer stops at 23 h 59 min, the calendar icon turns at midnight, and old weather is never called “Today”.
- **Wi-Fi, finished.** See the password while you type, forget a network, and read what went wrong. Rows stay put under your pointer.
- **Your settings are safe.** One wrong value in the file no longer costs you the others.

**On the way:** battery and charging.

> [!NOTE]
> Angland is young. It is built and tested on Arch Linux with Hyprland and an NVIDIA card; other setups may need work. The login for
> college networks was tested with a stand-in, not yet on a real campus.

## Install

### Linux

You need a Wayland desktop with layer-shell. Hyprland is the one it is made for. On Arch Linux, get what it takes:

```bash
sudo pacman -S --needed git base-devel cmake ninja wayland libglvnd vulkan-headers vulkan-icd-loader pipewire \
  freetype2 harfbuzz fontconfig libxkbcommon systemd-libs dbus curl libutf8proc \
  qt6-base qt6-declarative qt6-wayland inter-font
```

Then build it. This takes a few minutes, installs into `~/.local`, and never asks for your password:

```bash
git clone -b v2 https://github.com/Angthebender/angland.git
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

On another distribution the packages have other names; the rest is the same.

### macOS

Angland does not run on a Mac. It draws on a part of Wayland that macOS does not have, and gets its music, sound and Wi-Fi from
Linux services, so this would be another program and not a build option. For a Mac there is
[Boring Notch](https://github.com/TheBoredTeam/boring.notch), which is free and open source.

## Use it

| Do this | To |
| --- | --- |
| Click the pill | Open the music player |
| Right-click the pill | Open Control Center |
| Middle-click the pill | Mute the sound |
| Drag it left | See Glance, your own page |
| Drag it right | See the tools |
| Drag it up | Hide it |
| Point at a notification | Read all of it |
| Press <kbd>N</kbd> in the calendar | Write a new event |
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

## Plugins

<img src="docs/images/settings-plugins.webp" width="100%" alt="The plugins page of the settings">

Add a reading or a button of your own beside the time, in Glance or with the tools. A plugin is a folder with a `plugin.json` and a
script in any language. This one shows how long the computer has been on:

```json
{
	"name": "Uptime",
	"icon": "stopwatch",
	"run": ["sh", "-c", "awk '{printf \"%d h\\n\", $1 / 3600}' /proc/uptime"],
	"every": 60
}
```

Put it into `~/.config/angland/plugins/uptime/`, then switch it on in **Settings > Plugins**. [The guide](docs/PLUGINS.md) has the rest.
A plugin can do whatever you can, so switch on only what you trust.

## Settings

<img src="docs/images/settings.webp" width="100%" alt="The settings window">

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

## Inspired by

- **Apple's Dynamic Island**, for the idea of one shape that is always there and becomes what you need.
- **[Tide Island](https://github.com/enhaoswen/Tide-Island-New)** by Swen Enhao and Elham Sadiqi, the island for Hyprland that
  Angland started from.
- **[Alcove](https://tryalcove.com)** and **[Boring Notch](https://github.com/TheBoredTeam/boring.notch)**, which showed how well
  this fits a desktop.

## License

Made by [Norden Sherpa](https://github.com/Angthebender). Free software under
the [GPL-3.0](LICENSE). See the [acknowledgements](ACKNOWLEDGEMENTS.md) for the open-source work inside it.

<sub>Not made or endorsed by Apple. Dynamic Island, iPhone and MacBook are trademarks of Apple Inc.</sub>
