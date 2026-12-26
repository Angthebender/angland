# Roadmap: version 2

The target is Alcove, on Arch with Hyprland. Ranked by how much you notice it every day against the work it takes (S, M, L).
v1 already has springs that reverse in motion, Liquid Glass with sliders, the player with cover and seek bar, a visualizer colored
by loudness, volume popups, device cards, notifications, timer, calendar, weather, wallpapers, one island per monitor and a
settings window. Those are not rebuilt.

The pill is a tool as much as a sign: whatever it shows, you should be able to change right there, without another window.

## Now
| # | Item | Branch | Work | Done when |
| --- | --- | --- | --- | --- |
| [x] 1 | **Scroll on the pill changes the volume**, and a middle click mutes | `scroll` | S | A wheel notch over the resting pill moves the volume 5 %, the popup shows it, and lists still scroll. Past the end the pill and the sliders stretch like rubber |
| [x] 2 | **Fullscreen**: the island leaves for films and games, and a ringing timer or critical notification still shows | `fullscreen` | M | A fullscreen window hides it on that monitor only, 0 % CPU, and an alert appears above the window |
| [x] 3 | **Choose the sound output and microphone** in Control Center, with mute | `audio` | M | Click the speaker, pick a device, sound moves there; unplugging it falls back without an empty list |
| [x] 4 | **Lighter player**: 4.5 % CPU with loud music today | `player` | M | The same tone reads at most 2 % and the bars look the same in screenshots |
| [x] 5 | **Missed notifications** list, in memory only, with clear all | `inbox` | M | Three missed ones are listed by app, one click opens the app, and a restart leaves nothing on disk |
| [x] 5a | **Cameras** beside outputs and microphones | `camera` | M | With two cameras one click picks the default, and the page says which apps follow it |
| [x] 5b | **Your own events** in the calendar: add, change, delete | `events` | M | An event made in the pill is there after a restart and in the file, and calendars from the web stay read-only |
| [x] 5c | **System monitor**: CPU and memory, in percent or in MB and GB, with the processes that use them | `monitor` | M | The numbers match `ps` and `free` in the same second, and nothing is read while no one looks |
| [x] 5d | **Plugins**: anyone can add an item to Glance, the resting pill and the tools | `plugins` | L | Two sample plugins show in all three places, and one that hangs, crashes or floods never disturbs the island |
| [x] 5g | **College and work Wi-Fi**: networks that ask for a login and a password (WPA Enterprise, eduroam), and those with a sign-in page (captive portal) | `enterprise` | M | On a mock NetworkManager a wrong login says so and a right one joins; a portal shows "Sign in" and opens its page |
| [x] 5e | **Every button again**: what is missing, what cannot be changed from here, what looks off | `polish` | M | Every page is opened, every button pressed, and each finding is fixed or in `missed.md` |
| [x] 5f | **README and video**: every feature with a picture (calendar, weather, wallpaper...), a short product video of the pill, Glance and the pages, installing, and what inspired it. Not the scrolling on the pill (director) | `readme` | M | The steps are run from a clean checkout, and the video plays on GitHub |
| [x] 6 | **Wi-Fi finished**: joined network first, forget, clear states for off, empty, wrong password, no adapter | `wifi` | M | Every state is reached against a mock and seen in a screenshot; rows never move under the pointer |
| [x] 7 | **Bluetooth finished**: real pairing prompts, forget, clear states | `bluetooth` | M | A mock device asks for a number and nothing pairs before you confirm it (fixes M-016) |
| [x] 7a | **Brightness from the pill**: scroll on its icon in Glance (director, 2026-12-26) | `brightness` | S | A notch over the sun moves it 5 %, beside it the volume; it works without a backlight too |
| [x] 7b | **Apps from the pill**, with sums answered in grey (director, 2026-12-26; it was left out on purpose before) | `launcher` | M | Tab fills the answer in, nothing else does; memory at rest as before |
| [ ] 8 | **File shelf**: drop files on the pill, drag them out later | `shelf` | L | Files dropped from a file manager wait in the pill, survive a restart and can be dragged into another app |
| [ ] 9 | **Next event in the pill**, ten minutes before it starts, with a join button for calls | `agenda` | M | A test event shows a countdown at 10 min, leaves at its start, and costs one timer |
| [ ] 10 | **Readable on bright windows**, plus reduce motion, reduce transparency and more contrast | `contrast` | M | Secondary text reaches 4.5:1 over white, and each switch in Settings shows at once |

## Next
| # | Item | Branch | Work | Done when |
| --- | --- | --- | --- | --- |
| [ ] 11 | Screenshot card: a new screenshot appears in the pill, to copy, open or put on the shelf | `capture` | M | Taking one with `grim` shows its picture within 0.5 s, and only the chosen folder is watched |
| [ ] 12 | Right time at once after sleep | `wake` | S | The clock uses a wall-clock timer; setting the test clock forward redraws it (M-053, M-063) |
| [ ] 13 | Two live activities: music and timer side by side, one click swaps them | `activities` | L | With both running each is one click away, and either can end first without a jump |
| [ ] 14 | Charging, unplugged and low battery | `power` | S | A mock UPower shows all three; nothing shows on a desktop without a battery |
| [ ] 15 | Clipboard history, opt-in | `clipboard` | M | The last 20 entries come from `cliphist`, one click copies, passwords marked as secret never show |
| [ ] 16 | Keyboard in every panel, with a visible focus ring | `keyboard` | M | Control Center, Wi-Fi and Bluetooth work with Tab, arrows, Return and Esc alone |
| [ ] 17 | Screen sharing and recording sign | `privacy` | S | A PipeWire screen cast lights a dot in under 0.5 s and it leaves with the stream |
| [ ] 18 | Swipe on the music pill to change the track | `gestures` | S | A flick skips once, the cover follows the finger, and it can be switched off |
| [ ] 19 | Quick settings inside the island: glass, pill page, monitors | `quick` | M | The three most used settings change without opening the window |
| [ ] 20 | Cover art off the frame loop | `artwork` | S | A 16 MB cover decodes on the worker and no frame is late (M-012) |
| [ ] 21 | Monitors: unplug, replug, other scales | `monitors` | M | Ten unplug cycles in the rig with a page open: no crash, no lost island, right bend (M-115) |
| [ ] 22 | Keyboard layout and Caps Lock popup | `keys` | S | Switching the layout shows its name for a second, from Hyprland's events |
| [x] 23 | **Power menu**: black screen, sleep, hibernate, restart, shut down (director, 2026-12-26) | `session` | S | The two that lose work need a second press; tested with a stand-in for logind only |
| [ ] 24 | Memory that stays put after use | `memory` | M | 200 open and close cycles add under 2 MB (M-007, M-146) |
| [ ] 25 | SVG app icons and WebP pictures, without a new dependency | `images` | L | Common app icons replace the bell, or the item is dropped with the reason |
| [ ] 26 | Package for Arch and a changelog for 2.0 | `release` | S | `makepkg` builds a clean checkout and the README shows v2 |

## Left out on purpose
- Lyrics or a song title in the pill: you decided against text there.
- Lock screen: `hyprlock` does it, and a bug there would be a security hole.
- Window overview: other tools do it better, and it would make the island heavier.
