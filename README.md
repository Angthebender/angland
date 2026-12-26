<div align="center">

<img src="settings/angland-settings.png" width="112" alt="">

# Angland

**An Apple-like island for the Linux desktop.**

One small pill at the top of your screen. It opens when you need it and steps aside when you don't.

[Features](#features) · [Performance](#performance) · [What you need](#what-you-need) · [Install](#install) · [Use it](#use-it) · [Plugins](#plugins) · [Settings](#settings) · [Help](#help)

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
- **Liquid Glass.** The edges bend and split the light behind them. This needs [one extra plugin](#liquid-glass); without it you get a
  clean blur.
- **Light.** No browser and no script engine inside. At rest it does nothing at all: [the numbers](#performance).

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

> [!NOTE]
> Angland is young. It is built and tested on Arch Linux with Hyprland and an NVIDIA card; other setups may need work.

## Performance

| What it is doing | Processor | Memory |
| --- | --- | --- |
| **Resting, showing the time** | **0.0 %** | **39 to 43 MB** |
| Hidden | 0.0 % | 43 MB |
| Glance, with live processor and memory | 0.1 % | 38 MB |
| Control Center open | 0.0 % | 39 MB |
| Activity open, reading every program | 0.4 to 5 % | 39 to 43 MB |
| Player open, the bars moving with loud music | 3 to 3.5 % | 44 MB |
| **A real desktop**, 5½ hours after the start, Glance always on | 0.2 % | 72 MB |

- **The processor is counted in percent of one core.** On the 16 threads of this computer, 3.5 % is about 0.2 % of the whole.
- **Memory grows a little with use**, most of it inside the graphics driver, so plan for 40 to 75 MB. `htop` shows more, around 200 MB,
  because it also counts the parts of the driver that all programs share.
- **It sleeps.** Nothing is redrawn while nothing changes. Processor and memory are only read while you can see them.
- **The settings window is a program of its own.** It takes about 200 MB while it is open and nothing once you close it.
- **On the disk** it takes 19 MB.

<sub>Measured on December 26, 2026: Ryzen 7 5800X, RTX 3060 Ti, two 1080p monitors at 240 and 120 Hz, OpenGL. All rows but the last come from a
clean test desktop without Liquid Glass. Blur and glass are drawn by Hyprland, so their cost counts there; it is not measured yet. Try it
yourself with <code>scripts/perf.sh idle</code>. Every change is compared in <a href="PERF.md">PERF.md</a>.</sub>

## What you need

**To run it at all**

| | |
| --- | --- |
| **A Wayland desktop with layer-shell** | Made for [Hyprland](https://hypr.land), and only tested there (0.57). It does not run on X11 or GNOME. |
| **A graphics card with OpenGL ES 3 or Vulkan** | Tested on NVIDIA. AMD and Intel should work but are not tested yet. |
| **PipeWire** | For the sound, the moving bars, and the camera and microphone dots. |

**For the extras.** Leave out what you don't need; the rest keeps working.

| For | You need |
| --- | --- |
| Liquid Glass | [hyprglass](#liquid-glass), a plugin for Hyprland |
| Wi-Fi | NetworkManager. College networks and sign-in pages need it; `iwd` works for the rest, but is not tested yet |
| Bluetooth | BlueZ, with its service running |
| Wallpapers | `awww` |
| Music | Any player that Linux can control: Spotify, a browser, mpv with `mpv-mpris` |
| Notifications | No other notification program, such as mako, dunst or swaync. If one runs, it keeps the job |
| Night Mode, keybinds | Hyprland |

### Liquid Glass

The bent light comes from [hyprglass](https://github.com/hyprnux/hyprglass), a free plugin by Hyprnux. Your Hyprland config has to be the
Lua one, `hyprland.lua`.

1. Install it with Hyprland's own plugin manager:
   ```bash
   hyprpm add https://github.com/hyprnux/hyprglass
   hyprpm enable hyprglass
   ```
   It is loaded with `hyprpm reload`, so let Hyprland run that when it starts.
2. Open **Angland Settings > Appearance**, press **Copy Line**, and paste the line at the end of `hyprland.lua`.
3. Set **Liquid**, how much it bends, and **Frost**, how soft it is, on the same page.

The plugin has to match your version of Hyprland, so run `hyprpm update` after Hyprland gets an update. Angland was tested with hyprglass 1.2.0.

### Good to know

- **No account, no tracking.** It goes online only for what you use: the weather ([Open-Meteo](https://open-meteo.com), for the city you
  typed), the calendars you add, and the cover of a song when the player gives a link to it.
- **Your things stay yours.** Notifications are never written to the disk. Wi-Fi passwords go straight to the system and are not kept by Angland.
- **No root.** It installs into your home folder and does not change your Hyprland config.
- **Not there yet:** battery and charging, and real tests of college Wi-Fi and Bluetooth pairing. Both were only tried with stand-ins.

## Install

### Linux

Look at [what you need](#what-you-need) first. On Arch Linux, get what it takes to build it:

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
| Open **Apps** there, or `angland apps` | Find and start an app, or type a sum like `10+12` and press <kbd>Tab</kbd> to keep the answer |
| Open **Power** there, or `angland power` | Black screen, sleep, hibernate, restart, shut down |
| Scroll on it | Change the volume; on the sun in Glance, the brightness |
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
hl.bind("SUPER + SPACE", hl.dsp.exec_cmd("angland apps"))
```

</td><td>

```ini
bind = SUPER SHIFT, M, exec, angland music
bind = SUPER SHIFT, C, exec, angland controls
bind = SUPER SHIFT, F, exec, angland toggle
bind = SUPER, SPACE, exec, angland apps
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
- **No blur behind the pill.** Turn on blur in Hyprland's `decoration` settings. For the bent edges, see [Liquid Glass](#liquid-glass).
- **No notifications.** Another program, such as mako or dunst, has the job. Stop it and Angland takes over.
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
