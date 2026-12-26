# Design

Goal: someone who uses an iPhone or Alcove should feel at home in one second. Quiet at rest, alive when touched.

Items marked **[HIG]** come from Apple's Live Activities and Materials guidelines. Everything else is this project's own
tuning, chosen to feel similar. Apple does not publish those numbers.

- https://developer.apple.com/design/human-interface-guidelines/live-activities
- https://developer.apple.com/design/human-interface-guidelines/materials

Sizes are logical pixels (1 px = 1 pt at scale 1).

## 1. Principles
1. **One object.** The island is a single shape that changes. Nothing pops up beside it: a second activity is a drop of the
   pill. It leaves through a neck and melts back into it (section 7).
2. **Glance first.** Compact shows one fact. Details wait for a click.
3. **Only speak when it matters.** Expand by itself only for things that need attention **[HIG]**.
4. **Things stay in place.** Artwork, icon and bars move to their expanded position. They do not fade out and reappear **[HIG]**.
5. **Leave immediately.** When an activity ends, it goes away **[HIG]**.
6. **If in doubt, remove it.** No decoration except the edge light (section 6), and no labels that repeat an icon.
7. **Ours.** No other island is a reference. When unsure, ask what Apple would ship on a MacBook.

## 2. Presentations
| Name | Size (w x h) | Radius | Use |
| --- | --- | --- | --- |
| Rest | 140 x 38 | 19 | Clock, or Glance (as wide as its items) |
| Compact | 180-260 x 38 | 19 | One activity: leading icon, trailing value |
| Minimal bubble | 38 x 38 | 19 | Second activity, detached, 8 px gap |
| HUD | 212 x 38 | 19 | Volume and brightness: the icon and a slim bar, no number |
| Device | 200-340 x 56 | 28 | A device came or went |
| Expanded | 372 x 84-160 | 36 | Player, timer alert |
| Notification card | up to 372 x 38, open up to 160 | half the height, at most 36 | One line at the top right; pointed at, the whole text |
| Drop panel | 372 x 84-238 | 36 | Timer page and its alert, 10 px below the pill, which keeps showing the time |
| Panel | 372 x up to 420, calendar with events 480 | 36 | Control Center, calendar, Wi-Fi, Bluetooth, settings-like lists |

Apple lists 36.67 pt compact height and expanded sizes of 371-408 x 84-160 pt **[HIG]**. The Panel size is our addition:
a desktop has a pointer and no separate Control Center.

**Priority** when several things want the island, highest first: critical notification or pairing prompt, user-opened
panel, HUD, notification, live activity (call, timer, music), rest. A HUD never closes a panel the user opened; it shows
inside it. When it leaves, the island returns to what it was showing.

## 3. Layout
- The gap below the pill equals the gap above it (10 px), whatever window gaps the compositor adds.
- Grid of 4. Expanded padding 16, compact padding 8 around round elements.
- **Concentric corners [HIG]:** inner radius = outer radius - padding, minimum 8. Compute it; never hard-code it.
- Equal margins on every side of a rounded element **[HIG]**. Leading and trailing sides should balance.
- Height follows content **[HIG]**. No empty space to keep a fixed size.
- Click targets are at least 28 x 28, 36 preferred, even when the icon is smaller.
- Primary actions in an expanded view: 3 at most.

**Panels** are built from circles and capsules only; tokens and parts are in `src/app/views/panel.hpp`.
- Round buttons are 40 px: with padding 16 their curve runs parallel to the panel's corner. 12 px between rows, 8 inside them.
- **Control Center**, top to bottom: time and date in one capsule (opens the calendar), battery ring, Silent, Night Mode and
  settings; Wi-Fi and Bluetooth capsules, whose circle switches the radio and whose rest opens its page; one bar per slider.
- **Sliders** are 40 px capsules that fill from the left, with the glyph inside. No knob, title or number.
- **Sound:** a round button at the end of the volume bar shows where the sound goes and opens the page: the volume, then outputs and
  microphones in rows of 44 px. The one in use has an accent circle around its icon. "Mute" sits beside each heading. The card's technical
  name is cut off ("HDA NVidia Digital Stereo (HDMI)" is "HDMI"), and the rest stands small at the right.
- **Muted** looks the same everywhere: the speaker keeps its place and size, a cross stands where the waves were, and the level is dimmed.
- **Weather:** picture 48 px and temperature 44 px on the left; condition, feels like and rain on the right; six hours; then today
  and six days in rows of 28 px: name, picture, chance of rain from 20 % on, low, a line, high. The line of a day covers its part of
  the week's range, colored by temperature; a white dot on today's is now. The header says how old it is. Control Center has its
  picture beside the date. A click on the weather in Glance opens it.
- **Tools**, one swipe from the clock: apps, calendar with the date in it, weather with its picture, timer, wallpaper, activity, Control
  Center, settings and power as round 30 px buttons, no text. The music needs no page: it is in the clock's pill and in Glance.
- **Wallpaper:** the pictures of one folder in two columns, 164 x 92. The one in use has a 3 px accent ring and a check, both of
  which spring to the next choice. The new wallpaper spreads from the island. The page stays open, to try another.
- A page's back button leads to where it was opened: Control Center, or the pill.
- **Brightness:** a sun in Glance whose rays fade as it gets darker, and a slider in Control Center. Without a backlight the picture itself
  is dimmed through Hyprland's color control, together with Night Mode, down to a fifth of the signal; it is back when the island ends.
- **Apps**, 372 wide: a 40 px capsule to type in, below it the programs in five columns, icon 48 and an 11 px name, 4.4 rows at most. The
  height follows what is found and the icons spring to their new places. The most used come first. The first one stands on a soft tile;
  arrows and Tab move that tile, Return opens. Pointing only lets an icon grow, since results move under a pointer that rests.
- **Sums:** "10+12" gets " = 22" behind it in tertiary white. Tab makes it part of the text and one can go on from there; Return copies it.
  Nothing grey for a number alone or an unfinished sum.
- **Power**, 372 x 110: five round 52 px buttons with an 11 px name: Black Screen, Sleep, Hibernate, Restart, Shut Down. The last two
  turn red and say "Confirm" for 4 s, and a second press sooner than 350 ms does not count. What the computer cannot do is dim, and says so
  when pressed. Arrows and Tab move a white ring, Return presses. It opens from Control Center, the tools, a key or `angland power`.
- **Black Screen** turns the monitors off and nothing else, once mouse and keys have rested for 0.7 s. Any key or movement brings them
  back, and that key or click does nothing else.
- **Workspaces in Glance** are dots: 4 px and faint when empty, 6 px with windows. The one in use opens into a 26 x 22 capsule with its
  number. An app that wants something turns its workspace's dot accent blue, 8 px, with one small bounce; a visit answers it.
  Every dot has 8 px of room, so nothing beside them moves.
- **Glance** reads like the Mac's menu bar: "Thu Dec 24  9:41 am", then icon and value, white, one weight. If the row
  does not fit, the date goes first. CPU and memory have room for two digits, so the pill keeps its width. Volume keeps
  all its waves and dims the silent ones, so the number never moves; muted is a cross and dimmed. Music is the cover
  (26, radius 9) and the bars, no title, and is gone while there is no player.
- **Calendar:** 40 px rows, weekends in secondary white, today in a red circle. Months lie under each other, so the buttons
  point up and down and scrolling moves the same way. The title goes back to today. The locale decides the first weekday.
- **Events:** up to three 4 px dots under a day, one per calendar in its color, white on today's circle. The chosen day has a
  `fill_hover` circle that springs from day to day; its events are listed below the month in rows of 40 px: a 4 px bar in the
  calendar's color, title and start, then place and end in secondary. A list that scrolls ends between the two lines of a row.
  Today is chosen on opening if it has events. Only rows that lead somewhere light up under the pointer: a link, or an event of one's own.
  The plus writes a new event in one line, with what was understood below it; the month chooses its day.
- **Calendar colors:** `#0A84FF` `#30D158` `#FF9F0A` `#BF5AF2` `#FF453A` `#64D2FF` `#FFD60A` `#AC8E68`.
- One quiet 11 px line at the bottom offers to connect a calendar, or says that one is offline or does not load. Never two.

**Notifications.** A card of their own at the top right, as high as the pill (38 px) with its 13 px text: picture, title and the start of
the message on one line. Pointed at, it opens to the whole text and the app's buttons; a critical one opens at once and stays. A click
goes to the app, a right click drops it, a push to the right only takes it off the screen. It never disturbs the pill or an open page. It
goes to the monitor in use, or to one without a film; a critical one comes above the film. The Notifications page keeps the last 50, in
memory only: a click goes to the app, the cross takes one away, Clear takes all.

**Activity.** CPU and memory as two tiles, then the programs, with all processes of one counted together. A click on a tile sorts by it,
the button at the top changes memory from percent to GB, here and in Glance. The order stands still while the pointer is on the list.
A click on a program offers "Quit" for 4 s; what the desktop needs, or belongs to the system, has no such offer. It reads every 2 s while
it is open and never otherwise. In Glance a click on CPU or memory opens it, on the volume the Sound page.

**Monitors.** There is one island, on the monitor in use; the others show a pill with the time and the privacy dots. Pointing at one of
those brings the island over, unless something is open: then it takes a click. Alerts and commands go to the monitor with the
focus. "Same on every monitor" in Settings mirrors it instead.

**Fullscreen.** A film or a game gets its monitor for itself: the island slides up and goes to a free monitor, or out of the screen if there
is none, and comes back afterwards. A ringing timer, a critical notification and whatever the user opens with a key come down over the
window and leave again. With one monitor, other notifications stay silent meanwhile. A maximized window is not fullscreen.

**Devices.** When one connects, the pill opens to 56 px: its icon (32) grows into the left round end from 0.4 on `expand`, then name
and "Connected" slide in 8 px, then the battery ring (34, green, red from 20 %) fills in the right end. No ring without a real
level; one that comes late joins in. It stays 2.5 s. A disconnect is shorter, 1.4 s, and dims the icon to 40 %. With more waiting:
1.5 and 1.0 s. A click opens Bluetooth for a Bluetooth device. Panels and HUDs come first; what waits longer than 10 s is dropped.
Icons are original, on the 22 px grid, in `resource/device-icons/src`. Apple's devices are filled shapes and every AirPods model has its
own, drawn by `tools/make_apple_icons.py` after the products, not after Apple's symbols; the others have a 1.5 px line.

**Status signs** sit at the right end of the collapsed pill: plain 6 px dots at 85 %, 4 px apart, microphone (orange in use, red while
muted), then camera (green in use). No dot when nothing is in use. Dots sit in the margin beside the time, so they neither
widen the pill nor move the time; they fade in and out in 180 ms. The director chose dots over icons, as on the iPhone: the one
exception to "never use color alone". A running timer or stopwatch is not a sign: it is the ball beside the pill.

### Ball
- 38 px, 8 px right of the pill. The pill does not move for it and stays centered.
- **Timer:** a 2 px orange ring that empties, with the time in it: "4:05", from ten minutes on "25m", from a hundred on "2h".
- **Stopwatch:** a faint ring with an orange hand that goes round once a minute. Paused content is dimmed to 55 %.
- A click opens its page. A countdown goes first if both run. While a page fills the pill, the ball is a part of it.

### Timer page
- **Setting:** three wheels (h, min, s) with the chosen row on a fill, larger numbers above; one row is 38 px. Scroll, drag, fling,
  click a neighbor, or type. Five presets start at once. The orange round button starts.
- **Countdown:** remaining time inside a 140 px ring that empties, and when it ends. Cancel on the left, pause on the right.
- **Stopwatch:** time with hundredths, start and stop on the right, lap or reset on the left, the last three laps below.
- **Keys:** digits set the marked wheel, Left/Right choose it, Up/Down turn it, Return or Space starts and pauses, Backspace
  clears or cancels, Tab changes the page, L laps, R resets or repeats, Esc closes.
- **Starting** a countdown closes the page: it shrinks to the ball. The stopwatch stays open for its laps.
- **The end:** the ball grows into an alert (372 x 84) under the pill with Repeat and Stop. A hidden pill comes down
  first. It takes no keyboard focus. If a panel is open, the alert is a 56 px row at its bottom instead. It gives up after 60 s.
- **Chime:** three rising notes (587, 880, 1318 Hz) made by the island itself, every 2 s, softer the first two times. Silent
  switches it off.
- Round buttons are 52 px, 1.03 under the pointer and 0.92 while pressed. Digits stand in cells of one width.

## 4. Type and icons
| Role | Size | Weight |
| --- | --- | --- |
| Large title / timer | 28 | 600 |
| Title | 15 | 600 |
| Body, clock | 14 | 500 |
| Secondary | 13 | 500 |
| Caption (use rarely) | 11 | 500 |

- Inter, falling back to the system sans. Medium weight or heavier **[HIG]**. Tabular digits for anything that counts.
- One line per label with an ellipsis. Track titles may scroll once when the player opens, then stop.
- Icons: one set, rounded, 1.75 px stroke at 20 px. Icons beside numbers are drawn on their 22 px grid. The chips (CPU,
  memory) have a 1 px body and pins on whole pixels around a solid core, so they stay sharp at scale 1; the rest has 1.5 px strokes. The SVGs are in `src/` beside the PNGs (`rsvg-convert -w 88 -h 88`). Text on material is white at 90 / 64 / 40 % for primary / secondary / disabled; full white glares on dark glass and is left to text and knobs on a color.

## 5. Color
| Token | Value | Use |
| --- | --- | --- |
| `accent` | `#0A84FF` | On state, selection, progress (not in the player, see section 8) |
| `green` | `#30D158` | Charging, connected, call |
| `yellow` | `#FFD60A` | Caution |
| `orange` | `#FF9F0A` | Timer, mic in use |
| `orange_soft` | `orange` 30 % | Empty part of the timer's ring, pause button |
| `on_orange` | black 85 % | Glyph on orange |
| `red` | `#FF453A` | Destructive, recording, low battery, loudest audio, today in the calendar |
| `fill` | white 10 % | Cards and off switches |
| `fill_hover` | white 16 % | Hover, empty part of a slider |
| `slider` | white 76 % | Filled part of a slider; 40 % while muted |

Color carries meaning, so never use it alone: pair it with an icon, length or text.

## 6. Liquid Glass
### Rule
Glass is for the outer island only. Inside it, use flat translucent fills. **Never stack glass on glass**, and use the
effect sparingly **[HIG]**. A slider knob or switch may take a glass highlight only while being dragged **[HIG]**.

### Presets
| Preset | Transparency | Blur | Liquid | Notes |
| --- | --- | --- | --- | --- |
| **Island** | 0 | 0 | 0 | Opaque black, as on the iPhone **[HIG]** |
| **Regular** | 88 | 50 | 50 | With hyprglass. Readable over anything; the glass dims what is bright |
| **Clear** | 92 | 10 | 75 | With hyprglass. Nearly water; for looking at |
| Without hyprglass | 45 / 65 | on | none | Regular / Clear with Hyprland's blur; the tint does the dimming |
| **Custom** | n/a | n/a | n/a | Selected automatically when a slider moves |

### Sliders (each 0-100, live, no restart)
| Slider | What it changes |
| --- | --- |
| **Transparency** | Tint alpha = `1 - transparency / 100` |
| **Blur** | How soft the background is |
| **Liquid** | Edge refraction, lens bend, rim highlight, slight color split |
| Tint | Black, wallpaper color or custom |
| Reduce transparency | Forces 0 transparency and turns Liquid off |
| Increase contrast | Brighter secondary text and a 1 px outline |
| Reduce motion | See section 7 |

All three at 0 must look exactly like the Island preset and cost no more than it.

### Where each effect comes from
Refraction bends the pixels *behind* the window, and only the compositor has those. So there are three tiers, detected at
start and shown in Settings:

| Tier | Needs | Transparency | Blur slider | Liquid slider |
| --- | --- | --- | --- | --- |
| A: full glass | Hyprland + `hyprglass` plugin | yes | yes, island only | Real refraction |
| B: native blur | Hyprland 0.56+ (`ext-background-effect-v1`) | yes | On/off per island. Strength is Hyprland's **global** setting | Rim light and sheen drawn by us; no bending |
| C: none | Anything else | minimum tint 80 % | hidden | Rim light only |

Settings must say this plainly, e.g. "Real refraction needs the hyprglass plugin." Never show a slider that does nothing.

### Tier A values
Tuned by eye over stripes, text, white paper and saturated color; the formulas are in `Glass::build()`. "Blur" above is
called **Frost** in Settings when the glass is on: it softens and dims the middle. "Liquid" is the rim: how wide, how
high and how strongly it bends, splits color and shines.

### Edge light
The island is lit from the top left, like an app icon: a 1 px line and a soft 7 px glow, brightest in the top left corner,
55 % of that in the bottom right one, nothing in the other two. Drawn in the rounded-rectangle shader; no extra pass.
Strength is `Island::k_edge_light`, 0.3. With hyprglass its bevel (0.16) and fresnel (0.14) add to it at Liquid 100; more, and
a gray band lies inside the rim over a bright wallpaper. The glass fades in over the tint's own alpha (`mask_feather`), or the outline is
a staircase.

### Readability floor
White text needs a black tint of at least **54 %** to reach 4.5:1 over a pure white window. Below that, show a small
"Text may be hard to read on bright windows" note in Settings and draw a soft dark shadow behind text. Do not block it.

## 7. Motion
| Token | Response / damping | Stiffness, damping (mass 1) | Use |
| --- | --- | --- | --- |
| `expand` | 0.42 s / 0.80 | 224, 24 | Rest or compact to expanded |
| `collapse` | 0.35 s / 1.00 | 322, 36 | Closing. No bounce |
| `swipe` | 0.38 s / 0.86 | 273, 28 | Page change after release |
| `drop` | 0.55 s / 0.79 | 130, 18 | A hidden island coming back down |
| `press` | 0.22 s / 0.86 | 816, 49 | Press to 0.97, hover to 1.03 |
| `rubber` | 0.35 s / 0.61 | 322, 22 | A slider stretched past its end, let go |

- Width, height and radius move together from the same spring, anchored at the top center.
- **Content timing:** old content fades out in the first 90 ms (blur-free, scale to 0.96). New content fades in from 70 ms
  over 200 ms, scale 0.96 to 1. Shared elements travel instead of fading.
- **Interruptible:** clicking mid-animation reverses it from the current position and speed.
- Drags follow the pointer 1:1. On release use its velocity. Past the end, resist with a rubber band.
- **Rubber band of a slider:** it gets longer by `d * 14 / (d + 14)`, with `d` = 0.55 x the distance past the end, and up to
  7 px thinner. The other end stays put, the glyph keeps its shape, the value stays at its limit.
- **Rubber pill:** scrolling past silent or 100 % makes the whole pill up to 18 px longer and 5 px thinner, then it springs back on
  `rubber`. Pushes do not add up, so its content always fits.
- **First start:** a dot grows into the pill in place. **Hidden** (swipe up, or `angland hide`): it slides up behind the edge
  and the windows get its space. **Back:** it drops down as a dot and opens on the way.
- Nothing lasts over 2 s **[HIG]**. HUD stays 1.25 s after the last change, notifications 5 s, paused while hovered.

### The drop
| Token | Stiffness, damping | Use |
| --- | --- | --- |
| `pull` | 340, 27 | Out of the pill, until the neck snaps |
| `swell` | 224, 24 | From there to the panel |
| `gather` | 322, 31 | Panel to ball |
| `melt` | 380, 34 | Back into the pill |
| `reach` | 1400, 70 | How far the two shapes reach for each other |
| `settle` | 500, 26 | The edge of the pill after it gave or took the drop |

- One shape: the distance fields of pill and drop are blended by a smooth minimum. The neck holds up to a gap of 17 px below and
  11 px at the side, snaps, and then the blend goes to zero. At rest there is no blend, so no bulge.
- The edge light follows the blended outline. Nothing is written across a neck: the content of a melting ball is gone at contact.
- Turns depend on where the drop is, never on a clock, so every moment can be interrupted.
- The pill gets 1.5 px thinner while the drop hangs on it. It never moves sideways.
- Content appears when the panel has 88 % of its width.
- **Reduce motion:** replace springs, scale and drift with a 150 ms cross-fade. The visualizer keeps color but moves at most 30 %.

## 8. Audio visualizer
Looks like the small one in the iPhone's island: a few rounded bars, always calm, clearly tied to the sound.

**Player.** 372 x 148, radius 36. Margins are measured to the ink: 16 above and left of the artwork, right of the last bar, and
below the play glyph. Artwork 56 with a concentric radius of 20. Play and pause are 22 high, previous and next 15. The progress
bar is 4 high and 8 while hovered or dragged; it is white, so the visualizer is the only color. Times keep one width per
digit: elapsed on the left, length on the right, `--:--` for what the player does not tell. Hovering a button shows a round
`fill`, pressing it `fill_hover`.

**Pill.** 140 x 38, as wide as the clock. Only the artwork (26, radius 9, 7 from the left) and the bars (13 from the right), no
text. Without a cover both sizes show the same note on `fill`. This page is one swipe right of the time. Artwork and bars are one pair of nodes that the pill and the
player hand to each other (`MusicParts`): they travel on the island's own spring, the title comes in at the artwork's side.

**Time with music.** While something plays, the clock page shows the artwork (26, 7 from the left), the time, and the date in secondary
("Fri Dec 25"); it is as wide as its content, about 206. It stays 8 s after a pause. No bars, so it costs no redraw. The artwork is the
shared one and travels to the player and back. The dots stand beside the date instead of in a margin.

**Shape.** Eight thin bars, like a voice waveform. Each is a dot when silent and grows from the middle in whole pixels, two at a time, so
both ends stay sharp. In the pill: 2 px wide, 2 px apart, up to 18 high, 30 px in all. In the player: 3, 3 and 27, 45 px. It is one
component; between the two the same bars move apart and get thicker. The bass is in the center and the highs are outside, with
a center emphasis, so it reads as one shape. Bars this thin need whole pixels: every page is an even number of pixels wide, signs included.

**Height** = that band's energy. The existing per-band auto-leveling is good for this; keep it.

**Color** = how loud it is. Auto-leveling removes loudness on purpose, so **do not derive color from bar height**. Add a
separate loudness reading:
1. RMS of each 512-sample hop, in dBFS.
2. Map -48 dB to 0 and -8 dB to 1, clamp.
3. Smooth: 80 ms rise, 400 ms fall.
4. Color ramp: white `#FFFFFF` up to `0.42` (-31 dB) · green `#30D158` from `0.60` to `0.92` (-24 to -11 dB) · red `#FF453A` from
   `0.97` (-9 dB). So a quiet passage is white, a song at a streaming level is green, and only loud peaks turn red. No blue or purple.
   Mixed in linear light with the strongest channel kept, so green turns to red through a short clear gold, not brown.
5. Each bar shifts by up to 0.02 along the ramp from its own height: life, but the group still reads as one color.
6. Height and color change in the same frame. The same bars and colors everywhere they appear.

| Setting | Options |
| --- | --- |
| Color mode | **Loudness** (default), White |
| Sensitivity | 0.5x-2x |
| Smoothness | Calm, Normal, Lively |

**Limits.** Redraw at 30 fps at most, only while playing and visible. No strobing: color may not go from one end to the
other faster than 80 ms. Paused: bars settle to dots (white 40 %) in 250 ms, then capture and redraw stop completely.
Playing but silent: the same dots without redraws, until sound returns.

## 9. Pointer and keyboard
| Input | Result |
| --- | --- |
| Hover | Swell to 1.03. Optional expand after 350 ms |
| Click compact | Open that activity |
| Click clock | Open Control Center |
| Click outside or Escape | Close |
| Horizontal drag or two-finger swipe | Change page, or skip track when music shows (setting) |
| Scroll on the pill | Volume, 5 % a notch; past the end it stretches. On the sun in Glance: brightness. Panels ignore it |
| Middle-click the pill | Mute |
| Right-click | Settings |
| Drag the pill up | Hide. Resting the pointer at the top edge for 120 ms brings it back |
| Tab, arrows, Return | Move and activate in panels, with a visible focus ring |

The island takes keyboard focus only for an open panel that needs it. Clicks outside the visible shape pass through to
the window below.

## 10. Never
Hard drop shadows · neon glow · pulsing to get attention · bouncing on close · text under 11 px · more than one accent
color per view · toasts next to the island · a spinner without a timeout · stretching text during a resize.
