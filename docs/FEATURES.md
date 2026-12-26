# Features

Checked on 2026-12-23 against the source of `Tide-island` 1.0.53 (Quickshell, no longer maintained) and `Tide-Island-New`
(C++ rewrite, commit 036c85e). Alcove details come from public reviews because its site could not be read; treat them as approximate.

Legend: **yes** · **part** · **no** · **?** not confirmed

| Feature | Old Tide | Rewrite | Alcove | Target | Phase |
| --- | --- | --- | --- | --- | --- |
| Clock at rest | yes | yes | n/a | Keep | 1 |
| Drag/swipe between pages | yes | yes | yes | Keep, retune to finger-tracking | 2 |
| Hover response | yes | yes | yes | Small swell; optional expand after delay | 2 |
| Adjustable opacity | yes | color alpha only | ? | Transparency slider | 3 |
| Background blur | on/off | on/off | ? | Blur slider | 3 |
| Liquid Glass refraction | no | no | ? | Liquid slider | 3 |
| Now Playing, artwork, seek | yes | yes | yes | Restyle, seek bar, output picker | 4 |
| Audio visualizer | 8 white bars (cava) | 5 bars (PipeWire) | yes | 8 thin bars, color shows loudness | 4 |
| Synced lyrics | yes | yes | ? | No: the pill shows no text (director, 2026-12-24) | - |
| Spotify like button | yes | yes | ? | Keep, optional | 4 |
| Volume and brightness HUD | yes | yes | yes | Restyle | 5 |
| Charging, unplugged, low battery | yes | part | yes | Complete; hide on desktops with no battery | 5 |
| Wi-Fi list, join, forget | yes | yes | no | Done in v2 | 5 |
| Bluetooth list, pair, connect | yes | yes, with codes, PIN and forget | ? | Try it with real devices (M-173) | 5 |
| Device-connected card with battery | yes | no | ? | Bluetooth, USB and headphone jack; 22 icons, one per AirPods model, own choice in Settings | 5 |
| Ethernet and VPN status | no | no | no | Show; VPN toggle for saved profiles | 5 |
| Night Light | yes | toggle looks like a stub | no | Wire to `hyprsunset` | 5 |
| Silent / Do Not Disturb | yes | toggle looks like a stub | part | Holds back all but critical notifications | 6 |
| Power profile | yes | no | no | `power-profiles-daemon` over D-Bus | 5 |
| Power menu | yes | no | no | Black screen, sleep, hibernate, restart, shut down; the last two ask first (director, 2026-12-26) | 5 |
| Notifications | yes | no | yes | On, if no other service has the name; marks the app's workspace (director, 2026-12-25). No history yet | 6 |
| Two activities at once | part | no | yes | Attached pill plus detached bubble | 6 |
| Timer | yes | no | no | Build | 6 |
| Mic, camera, screen-share dot | recording dot | no | ? | Build from PipeWire | 6 |
| Calendar glance | yes, with notes | no | yes | Month view with the events of Google, iCloud, Outlook and other iCal links; read-only | 7 |
| Weather | yes | no | no | Now, rain, next hours, seven days; in Glance if wanted; off until a city is set | 7 |
| Clipboard history | yes | no | no | Via `cliphist`, opt-in | 7 |
| File shelf | yes | no | no | Build | 7 |
| App launcher | yes | no | no | Apps page with search and a calculator; costs nothing while it is closed (director, 2026-12-26) | 7 |
| CPU, RAM, workspaces page | yes | yes | no | Glance: also date and time, volume, weather and music; sample only while visible | 7 |
| Auto-hide, hide in fullscreen | auto-hide | no | ? | Both | 2 |
| Monitors | one per screen | compositor picks | ? | The island where the user is, the time on the others; mirrored if wanted | 2 |
| Keybinds and IPC | yes | debug stdin only | ? | `islandctl` | 1 |
| Live settings reload | yes | restart needed | yes | inotify, instant | 1 |
| Settings app | yes | yes | yes | Restyle, live preview | 3 |
| Wallpaper picker | yes | no | no | From the tools page, through `awww` (director, 2026-12-25) | 7 |
| Workspace overview | yes | no | no | Later. Hyprland tools do this | n/a |
| Lock screen | yes | no | widgets | Later. Security-critical, use `hyprlock` | n/a |

## Acceptance details

### Wi-Fi
- Backends: NetworkManager, or iwd when it runs alone. Both already exist in `src/backend/wifi`.
- States: no adapter, off, scanning, empty, list, joining, joined, wrong password, out of range, denied, daemon missing.
- The list shows the joined network first, then by strength. Rows do not jump while the pointer is over the list.
- Password field: hidden text, reveal button, Return joins, Escape goes back. Error stays inline and keeps the text.
- WEP and 802.1X without a saved profile: say it is unsupported and offer to open `nm-connection-editor` if installed.
- Never leave a spinner running forever. Every action has a timeout.

### Bluetooth
- Backend: BlueZ over D-Bus. In `src/backend/bluetooth`, including a pairing agent that asks the user. A pairing goes on when the panel closes, and the pill tells how it ended.
- Pairing kinds: just works, confirm a 6-digit number, enter a PIN, show a passkey. Test each kind you have hardware for.
- Rows show type icon, name, state and battery when reported.
- Headphones connecting shows a compact card: icon left, battery ring right, about 2.5 s.
- Scanning stops when the panel closes.

### Audio
- Volume, mute, output picker, input picker through PipeWire. Dragging must track the pointer with no lag.
- Volume above 100% is off by default.

### Notifications (opt-in)
- Only one program can own `org.freedesktop.Notifications`. Detect mako, dunst or swaync, explain it, and never kill it.
- Supports title, body, icon, image, urgency, actions, replace, expire. Critical ones stay until dismissed.
- Setting to hide contents while the screen is shared.

### Settings
Every option: default value, live preview, reset. Unknown keys in the config survive a save. A broken file falls back to
the last good settings and shows one message.
