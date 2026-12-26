# missed.md

Everything that was missed, broken, skipped or assumed. Add an entry the moment you find it. Newest first.

**Rules**
- One entry per problem. Search first; if it came back, reopen the old entry and add "Regressed".
- Close only with evidence: the command and its result. "Looks fine" is not evidence.
- Closing is done by the test-engineer or a judge, not by whoever wrote the fix.
- When the same kind of mistake happens twice, add a line to **Lessons** and a test.

**Severity:** P0 crash, data loss, secret leak · P1 broken feature or budget · P2 visibly off · P3 nice to have
**Type:** bug · gap · regression · perf · design · untested · assumption

## Template
```text
### M-114 · P2 · bug · the glass had a visible seam between the bent rim and the flat middle
Found: 2026-12-24, by the director. Worse on scale 1 monitors, where the same numbers bend twice as much. Fixed the same day
in `Glass::build()`; checked at scale 1 in captures. Waiting for the test-engineer.

### M-115 · P3 · gap · a monitor of another scale plugged in later keeps the old bend until the next change of look or start
Found: 2026-12-24, lead. `Glass::apply()` reads the scale only then.

### M-113 · P1 · untested · keybinds from Settings were never tried with real key presses
Found: 2026-12-23, lead. The test needs the director's yes. Until then there are none by default; the Keybinds page suggests five.
Tried 2026-12-24 by the lead with the director's yes, in a nested Hyprland with a virtual keyboard: binding, reload, conflicts,
Replace, clean-up after a kill and recording keys all passed (18 checks). Waiting for the test-engineer. Still none by default.

### M-110 · P1 · untested · Liquid Glass on the real desktop
Found: 2026-12-23, lead. Seen only in the nested session: 4K at scale 2 and 1080p, captures, CPU equal to the black pill.
Not measured: GPU time on the real 240 Hz screens, and with a video moving behind the island. The user has to add one line.

### M-111 · P2 · gap · the island cannot show dark text on a bright window
Found: 2026-12-23, lead. Apple's glass flips its text; ours dims the glass (white text about 4:1 in Clear, 6:1 in Regular,
computed from the shader, secondary text less).

### M-112 · P3 · gap · the preview in Settings draws no bent edge
Found: 2026-12-23, lead. It shows tint and blur only; the real pill at the top of the screen changes live.

### M-095 · P2 · perf · the open page of a timer under six minutes redrew at 30 fps
Found: 2026-12-23, lead, measuring after the merge: 2 % and 122 wakeups/s with 5 min left, 5 wakeups/s with 20 min
Where: `clock_tools.cpp`, `get_next()`: whole seconds divided by 360 gave 0. Fixed the same day; waiting for the test-engineer.

### M-079 · P1 · bug · a quick flick of the pill was lost
Found: 2026-12-23, lead, checking how to reach Glance; the director had not found that page either
Where: `state_manager.cpp`, `sync_surface()`; `swipe_view.cpp`, `end_drag()`
What happened: Hyprland ends a press once the pointer leaves the input area, and the area grew only a frame after the drag
began. Quick drags failed in about 4 of 5 tries. A short flick was also judged by distance alone.
Changed: the press takes the whole surface at once, and a flick carries on for 0.15 s, one page at most. 12 of 12 quick and
8 of 8 short flicks land (`build/rig/flick.sh`). Waiting for the test-engineer.

### M-000 · P2 · bug · short title
Found: date, by whom, while doing what
Where: file:line or state
What happens / what should happen:
Cause:
Fix: commit
Evidence:
```

## UX audit, 2026-12-25

Asked for by the director. Every page was opened and used in private nested Hyprland rigs, with made-up Wi-Fi and Bluetooth, on the build
of commit `0a8dced`. Nothing was fixed. Entries are `UX-` so that they do not clash with the M-numbers. Pictures: `build/uxaudit/shots/`.
**Do these first:** UX-01, UX-02, UX-03, UX-05, UX-06.

### Consider removing or merging: things with a shape of their own
DESIGN section 1 says "One object. Nothing pops up beside it". Six things do not keep to that. Each needs the director's yes or no.

| What | What it does now | Proposal |
| --- | --- | --- |
| Volume popup over Glance | Throws the whole row away for a small pill, then brings it back | **Remove** when Glance shows the volume (UX-02) |
| Volume popup over the clock | The clock turns into a bar | Keep. It is the pill itself, as on the iPhone |
| Card "JBL Flip 6 Connected" | Also comes for a device you just connected on the Bluetooth page | **Remove** in that case (UX-26). Keep it for all others |
| Notification card, top right | A second pill, far from the island | Decide: let it grow out of the pill, or keep it and change DESIGN section 1, which forbids it |
| Timer page | The only page that hangs below the pill as a second panel | Decide: open in the pill like the other pages, or keep the drop as the one exception |
| Timer ball | A second small circle beside the pill | Keep. The iPhone does the same with two activities |

### P1: fix first

### UX-01 · P1 · design · the volume has two different icons, and one is fat
Popup and sliders draw a hollow speaker with thick lines (`resource/volume-icons`, about 23 x 18 px in the popup). Glance draws a solid,
smaller one with thin waves (`resource/custom-icons/volume-*`, 17 x 14 px). The waves of the hollow one also run into the speaker.
Should be: one drawing everywhere, the solid one, and only its size changes. Then delete the other set.
Where: `k_volume` in `sysinfo.cpp`, `show_glyph()` in `levels.cpp`, `k_volume_waves` in `custom_view.cpp`. Picture: `zoom.png`. Law: consistency.

### UX-02 · P1 · design · the volume popup replaces a pill that already shows the volume
With Glance at rest, one volume step shrinks the 640 px row to a 212 px bar, and 1.25 s later it grows back. Time, music and workspaces are
gone meanwhile, for a number that was already there. Picture: `s25.png`.
Should be: with Volume in Glance, change it in place: the icon and number light up, or a thin bar runs under them. No resize.
Where: `sysinfo.cpp`, where the popup opens. Laws: things stay in place (DESIGN 1.4), one object (1.1).

### UX-03 · P1 · design · a click that just misses a button closes the whole page
Any click on empty space inside an open page closes it. Clicked on a 31 px grid: 25 of 74 points in Control Center, 35 of 55 on the Bluetooth
page and 29 of 44 in the player closed it (the grids do not reach the last rows). It happened by accident several times in this audit, beside
the Wi-Fi switch, the month title and the Timer tab. On the password page it also throws away what was typed.
Should be: empty space inside does nothing. Esc, a click outside and the same key again close it. Give small controls a larger click area.
Where: `on_bg_click()` in `state_manager.cpp`. README ("Click again to close") changes with it. Laws: Fitts, forgiveness.

### UX-04 · P1 · gap · changing the volume shows nothing while the player or calendar is open
Volume keys pressed over the player and over the calendar: the sound changes, the screen does not. Only Control Center and Sound show it.
DESIGN section 2 says the popup "shows inside" an open page. Most missed in the player, where people change the volume.
Should be: a slim bar inside the open page for 1.25 s, or a volume bar in the player. Law: visible system status.

### UX-05 · P1 · bug · an urgent notification waits behind an ordinary one
"Backup finished", and 0.3 s later a critical "Battery: Plug in now": the battery warning came only after the first card had left, over 4 s
later. DESIGN section 2 puts critical first. It also looks exactly like an ordinary card.
Should be: it replaces the card at once, the ordinary one waits, and it has a red or orange picture.
Where: `on_message()` in `notification_view.cpp` shows the next card only `if(!current)`. Picture: `s24.png`.

### UX-06 · P1 · FIXED on `wifi` and `bluetooth` · rows move under the pointer, so you pick the wrong one
Wi-Fi: an error line ("This network needs a saved profile") pushes the list down by 17 px. The next click, where "Old Router WEP" had been, chose
"WPA3 Only". Bluetooth: a device that gets paired jumps up the list, and another one lands under the pointer.
Should be: the message goes into the row it is about, and the order stays until the pointer leaves the list. Related: roadmap 6 and 7.
Pictures: `s13.png`, `s7.png`. Law: stability.

### UX-07 · P1 · FIXED on `wifi` · joining a Wi-Fi network shows no sign of work
After Return in the password field nothing changes until it works or fails: no spinner, no "Joining…". An open network shows nothing either.
There is no Join button and no way to see the password, though FEATURES asks for one. "Incorrect password" is plain white text.
Should be: a Join button that turns into a spinner, an eye button, the error in red beside the field, and the old password selected.

### UX-08 · P1 · design · text is too weak over a bright window
Measured over white. Small text needs 4.5:1. Default tint: main text 4.2, secondary 2.97, faint 2.06. The director's own tint (47 %): 3.2, 2.4 and 1.8.
Affected: section names, "Connected", the date, "Updated 2 min ago", locks, weekends. Same problem as M-055 and M-111, now with numbers.
Should be: a darker tint when it is bright behind, and secondary text at 80 % or more. Roadmap 10 should move up.

### UX-09 · P1 · FIXED on `bluetooth` · the Bluetooth page is blank when Bluetooth is off or missing
Off, and with no adapter at all: a tall empty panel with a switch. No words, and without an adapter the switch still looks usable.
Should be: "Bluetooth is off" with the switch, "No Bluetooth adapter" without it, and a panel only as high as that. Picture: `s23.png`.

### UX-10 · P1 · design · clicking the clock without music leads to a dead end
It opens "Not Playing. Your music will show up here", with nothing to do. DESIGN section 9 says a click on the clock opens Control Center and a right
click opens Settings; the build and README do player and Control Center.
Should be: the player if something plays, else Control Center. Then write one version into all three places.

### P2: clearly off

### UX-11 · P2 · bug · the volume pictures disagree about how loud it is
10 %: no wave in the popup, one in Glance. 40 %: one and two. 67 %: two and three. At 0 % the sliders show the crossed speaker and the popup
shows a plain one, the same as at 10 %. Muted, Glance still says "100%" beside the cross.
Should be: one shared function: 0 = crossed, up to 33 % one wave, up to 66 % two, above that three. Muted shows the cross and no number.
Where: `level_of()` in `sysinfo.cpp`, `glyph_of()` in `levels.cpp`, `wave_count()` in `custom_view.cpp`.

### UX-12 · P2 · design · Esc and the back button do different things
Control Center > Wi-Fi: back returns to Control Center, Esc closes everything. On the password and city pages Esc does go back one step.
Should be: Esc is always one step back. Where: `handle_key()` in `state_manager.cpp`.

### UX-13 · P2 · FIXED on `wifi` · a saved, protected network looks like an open one
The lock is hidden for saved networks, so "Home Fiber 5G" and an open café network look the same. That is a safety question.
Should be: the lock always means "protected"; saved ones get a word or a check. Where: `set_visible(r.lock, …)` in `cc_wifi.cpp`.

### UX-14 · P2 · FIXED on `bluetooth` · Control Center says "off" for a moment every time it opens
Wi-Fi and Bluetooth appear with a line through them on a blue circle and only then turn on, though both were on all along (`f_3.png` to `f_6.png`).
Should be: open in the true state. The animation belongs to a click only.

### UX-15 · P2 · design · the Night Mode button is a crescent, and "off" is drawn in two ways
On Apple devices the crescent means Do Not Disturb; warm light is a sun. Here it sits right beside the bell, which is Silent. The bell is plain when
its button is off, the moon is crossed out when off, so one of the two always looks wrong.
Should be: a sun with a small moon for Night Mode, and the same rule for both: plain when off, filled circle when on. `control_center.cpp`.

### UX-16 · P2 · design · the timer wheels turn the wrong way round
With 5 min chosen, 6 stands above and 4 below. On the iPhone the smaller number is above. Scrolling down makes the time shorter.
Should be: 4 above, 6 below, and scrolling down goes up in time. Where: `timer_view.cpp`. Law: Jakob (what people know from elsewhere).

### UX-17 · P2 · design · the password page keeps the height of the list
One field at the top of a 420 px panel, more than half of it empty. DESIGN section 3: "Height follows content". Shrink it, as Weather's city page does.

### UX-18 · P2 · FIXED for Bluetooth on `bluetooth`, Wi-Fi is open · the Bluetooth and Wi-Fi pages say the same thing three times
Heading "Connected", line "Connected · 82%", button "Disconnect". Wi-Fi: "Current Network", "Connected" and a check.
Should be: no "Connected" line, only "82 %"; and the button shows when you point at the row. DESIGN 1.6: "If in doubt, remove it".

### UX-19 · P2 · gap · nothing in Glance shows that it can be clicked
DESIGN says a click on the weather opens its page, but pointing at any item changes nothing (seen; the clicks were not tried). The tools light up;
items of Glance that can be clicked should too.

### UX-20 · P2 · bug · Glance changes its width with the volume
0 %, 34 % and 100 % give three widths, and every item moves sideways. CPU and memory got room for their digits in M-127; volume needs room for three.

### UX-21 · P2 · gap · the pages beside the clock are hidden, and the pill gets stuck on Tools
Nothing tells you that Tools and Glance are one swipe away. After opening Tools the pill was still there 12 s later, without the time.
Should be: small page dots while dragging and on pointing, and back to the resting page after about 10 s without the pointer.

### UX-22 · P2 · design · the date and time are written in several ways
"2:10 pm Fri Dec 25" with music, "Fri Dec 25 2:10 pm" in Glance, "Fri, Dec 25" in Control Center; "2:11 pm" on the clock and "12 PM" in the weather.
Should be: one function for each, used everywhere. The hours of the weather begin with "Now".

### UX-23 · P2 · design · with music, the date appears for no reason, and nothing shows that it plays
Cover, time and date. The date has nothing to do with the music, and the cover alone looks like a picture.
Should be: cover left, time, bars right, no date. Cost: DESIGN section 8 left the bars out so that the pill never redraws. That is a real trade.

### UX-24 · P2 · bug · closing the paused player drops the cover at once
DESIGN section 8 says that it stays for 8 s after a pause. Pause, Esc: only the time is left. Related: M-136.

### UX-25 · P2 · gap · a running timer cannot be seen while Control Center is open
The ball goes into the page and nothing in the page shows it. A ringing timer does get a row at the bottom; give a running one the same small row.

### UX-26 · P2 · FIXED on `bluetooth` · a card for something you just did yourself
"JBL Flip 6 Connected" came seconds after it had been connected, and shown as connected, on the Bluetooth page. Drop the card if that page showed it.

### UX-27 · P2 · gap · waiting notifications give no sign
Three arrive together: the first shows for five seconds, and nothing says that two more wait. Show "+2" at the right end of the card.

### UX-28 · P2 · design · the icons are not one family
Hollow and thin (bell, moon, Wi-Fi), solid and heavy (gear), half solid (calendar, picture). The gear is the heaviest thing in every row. Control
Center has two bells with different meanings: Silent, and the list. Should be: one line weight, a lighter gear, and a tray icon for the list.

### UX-29 · P2 · bug · an emoji in a network name is a white block
"Émile's iPhone" with a phone emoji ends in a white bar. Noto Color Emoji is installed, so it is probably painted over in the color of the text; not traced.

### UX-30 · P2 · gap · clicking the artwork closes the player
On the iPhone it opens the app. Should do the same here (MPRIS has `Raise`), with a small press effect.

### P3: polish

### UX-31 · P3 · design · Control Center cuts names too early
"Home Fib…", "AirPods…" and even "Unavaila…". Drop the arrow or use smaller text (M-056). Never cut our own words: "None" fits.

### UX-32 · P3 · bug · the stretched volume bar slides over the output button
Pulled past 100 % in Control Center, the white bar covers part of the round button beside it. Let the button move along, or stretch less.

### UX-33 · P3 · design · "No notifications" is a button to an empty page
Hide the row when there is nothing, or show it without the arrow.

### UX-34 · P3 · design · the calendar does not answer
Without a connected calendar, pointing at or clicking a day does nothing. The title goes back to today, but nothing tells you. Show a "Today" button
when another month is open.

### UX-35 · P3 · design · lists are cut through the middle of a row
Wi-Fi and Bluetooth end in half a line of text. Fade the last 16 px, or end between two rows.

### UX-36 · P3 · design · the number in the calendar icon is 9 px
DESIGN section 10: never under 11 px. Where: `k_day_font` in `tools_view.cpp`.

### UX-37 · P3 · design · the city search waits for Return
Typing "paris" shows nothing until Return. Search by itself after a short pause, as Weather on the iPhone does.

### UX-38 · P3 · design · Settings has pages with a single switch
Clock and Notifications have one switch each, Advanced two rows. Clock could go into Glance, and Advanced into About. Notifications still says "The pill opens
for them", but since `inbox` they are a card at the top right.

### UX-39 · P3 · FIXED for Bluetooth on `bluetooth`, Wi-Fi is open · switches wait for the system before they move
With a Bluetooth service that took 0.4 s, the switch stayed blue until the answer. It should move at once and go back if it fails. Law: Doherty.

### Which rules are broken where
| Rule | In plain words | Entries |
| --- | --- | --- |
| Consistency | The same thing looks and works the same everywhere | 01, 11, 12, 15, 22, 24, 28 |
| Visible status | Always show what is going on | 04, 07, 09, 14, 21, 23, 25, 27, 39 |
| Fitts, forgiveness | Easy to hit, and a miss costs nothing | 03, 06, 32 |
| Jakob | Works as people know it from other devices | 10, 15, 16, 30, 37 |
| Things stay in place | Nothing jumps or moves without need | 02, 06, 20 |
| Less is more | No repeats, no dead ends, no extra shapes | 02, 10, 17, 18, 26, 33, 38 |
| Readable | Enough contrast, never tiny, never cut | 08, 29, 31, 35, 36 |
| Shows what can be done | You can see what is clickable | 19, 21, 34 |
| Prevents mistakes | Safety and urgency are clear | 05, 13 |

### What already feels right: do not touch
The shape opening from the pill, the player's layout and seek bar, the tools lighting up, the sound page with its blue "Muted", the stopwatch with laps, clearing the
notifications, the wallpaper page, fullscreen making way, and hiding and coming back at the top edge. No crash in the whole audit.

### Not tested
- Real Wi-Fi, Bluetooth, headphones, a touchpad, a battery, brightness (this computer has no backlight) and Liquid Glass with hyprglass.
- The Wi-Fi page while off or without an adapter. The color of Night Mode, which a screenshot cannot show. Events of a connected calendar.
- Changing the options in Settings: its pages were opened and read, not every control was used. Focus with Tab.
- The Activity page and plugins, which are newer than the tested build. Motion was judged from single frames, not by eye on a screen.
- Not literally every pixel: a click every 31 px in Control Center and the player and every 38 px on Bluetooth, and the buttons by hand elsewhere.

## Open

### M-177 · P3 · open · apps page: what was not watched, and what is missing
UNVERIFIED on 2026-12-26: starting a real program and one that needs a terminal. In the rig only a probe was started (`build/rig/apps.sh BIN
launch`): right words, home folder, none of our driver settings, and it outlived the island. The service file got `KillMode=process` for that,
not tried under systemd. Missing: paste into the field, entries that start only over D-Bus, and an icon from the web or a Flatpak that is not
in the usual folders gets a letter. SVG icons need `rsvg-convert`; without it, small PNG files or letters show.

### M-176 · P2 · open · power menu: what was not watched
UNVERIFIED on 2026-12-26: real sleep, hibernate, restart and shut down. The rig's system bus is the real one, so they were only sent to
`tools/mock_logind.py` (`build/rig/power.sh BIN press`); never open the page in a rig without it. Black Screen was watched on a virtual monitor
only (`power.sh BIN dark`): dark after 0.7 s, back on a movement and on a key, back when the island ends. If the island crashes while it is
dark, Hyprland keeps the monitors off until a key is pressed, if `misc:key_press_enables_dpms` is on, else until `hyprctl dispatch dpms on`.

### M-175 · P3 · open · brightness: what was not watched
UNVERIFIED on 2026-12-26: a real backlight (this computer has none, see M-054) and how the dimmed picture looks, because a screenshot is taken
before the monitor's color matrix. Watched in the rig with `build/rig/bright.sh`: the icon, the popup, both ends, the slider, and the matrix
that Hyprland was sent, 0.96 down to 0.21 and back, with the control given back at 100 %. On an OLED or HDR screen it was not tried.

### M-174 · P2 · open · on the director's real desktop it takes 72 MB, not the 45 the README said
Found: 2026-12-26, lead, `scripts/perf.sh idle 60` on v2 (dcab02e) after 5.5 h with glass, calendars and Glance: 0.20 %, 71.5 MB, 14 wakeups/s. The heap is
18 MB (about 8 in the rig), `nvidiactl` 17, the driver's libraries 18. Not known: what fills the heap, and whether it keeps growing. Look again later.
Also: the Activity page took 0.4, 1.5 and 5.1 % in three samples; rows that change places are animated. The player takes 3.0 to 3.5 %, budget 2.

### M-173 · P2 · open · Bluetooth: what was not watched, and what is missing
UNVERIFIED on 2026-12-26: every real device, as pairing or disconnecting one needs the director's yes. Watched only against `tools/mock_bluez.py`.
Missing: only the first adapter is used; a phone cannot start the pairing from its side; a pairing nobody answers ends after 60 to 90 s (not waited for).
Lesson: `cmake --install build/v2-asan` writes over `build/v2-prefix`. Start `build/v2-asan/angland` itself, and never install it.

### M-172 · P2 · open · Wi-Fi: what was not watched, and what is missing
UNVERIFIED on 2026-12-25: a real network, iwd (not installed, no stand-in; a saved network is now tried twice before it asks), and Bluetooth finding a lost
bus again (same code as Wi-Fi). Missing: paste into a field, and `Devices` (popups for connected devices) does not look for a lost bus again.
Watched against the stand-in: `build/rig/wifi_page.sh` with states, join, login, portal, rows, hang, bus and dead (accents).

### M-170 · P2 · closed · the wallpaper page flashed a blue block when it opened
Seen while filming on 2026-12-25: the ring around the chosen picture is a solid shape, and it was there before the picture. It now waits for the picture.
Closed 2026-12-25: filmed again at a quarter of the speed (`shoot.sh burst wallpaper`), no blue block in the frames looked at.

### M-171 · P2 · lesson · the README preview was choppy
The director saw it. The old one ran at about 18 pictures a second. Now 50, rendered at 50 and not thinned out from 60. Two traps: `libwebp_anim` leaves
ghost blocks on slow gradients (use `libwebp`, whole frames), and filming live drops frames (film at a quarter of the speed).

### M-169 · P3 · open · parts of the polish pass that were not watched
UNVERIFIED on 2026-12-25: the Sound page going back when PipeWire refuses a device (MF-25), a device renamed while the page is open (MF-24), the cover
check after a drag (MF-16), the bolt in Control Center with a real battery (MF-10), and systemd reading exit code 3 (MF-45; the code itself was seen).

### M-167 · P3 · closed · the settings window logs a TypeError at the start
`CustomItemsEditor.qml:70: Cannot call method 'find' of undefined`, at every start on 2026-12-25. The Glance page looks right, so the list is only not there yet.
Closed 2026-12-25: `definition()` waits for the list; `polish.sh` counts 0 TypeErrors in the log.

### M-168 · P3 · closed · a closed settings window stays behind as a zombie process
Two `[angland-settings] <defunct>` below the running v1 island on 2026-12-25. Check whether `spawn()` in `src/app/control.cpp` still leaves them in v2.
Closed 2026-12-25, by reading: `spawn()` collects the ended ones each time it starts another, so only the last few wait. They hold no memory.

### M-165 · P2 · closed · the ring on the wallpaper page slid behind the pictures as a blue block
Seen while filming on 2026-12-25: between two pictures it filled the gaps. It now appears at the chosen one. Evidence: `film.sh wallpaper` and `stills.sh`.

### M-166 · P2 · lesson · the director's college was named in pushed files
The stand-in for NetworkManager and a test used its name and domain (branches `enterprise` and `events`, 2026-12-25). Replaced by "Campus" and "college.edu";
older commits still have it, as nothing may be force-pushed. Test data has made-up names from now on.

### M-164 · P2 · gap · own events: what they cannot do yet
One time of a repeating event cannot be taken out, they have no place and no reminder, and an event of several days needs a repeat. Days such as
"Mon and Wed" are two events. Their blue is fixed.

### M-163 · P1 · lesson · a test wrote into the real config folder
`own_events_test` set `XDG_CONFIG_HOME`, but `Config::get_path()` follows `HOME`, so it left an `events.json` in `~/.config/angland` (2026-12-25). It was new
and held only the test's own line; removed. The test now sets `HOME` and stops if the path is not in its own folder. That the config ignores
`XDG_CONFIG_HOME` is a gap of its own: open.

### M-162 · P1 · UNVERIFIED · login networks were only tried on a stand-in for NetworkManager
`tools/mock_network_manager.py` takes the same calls, but it is no radio and no login server. Not tried: a real college or eduroam network, which reason
the real daemon gives for a refused login, and whether their certificate passes "Check that the network is genuine". Try it on campus.
Without an "@" in the user name only the certificate is checked, not whose it is. WPA3 Enterprise with 192 bit is joined as plain `wpa-eap`, which such a network refuses.
A page that is closed while it connects still leaves the new profile behind (MF-05). With iwd these networks need a profile made by the administrator.

### M-161 · P2 · question · the director says scrolling on the pill does not change the volume
Their island runs from `build/prefix`, which is v1; scrolling came with v2 and worked in the rig (2026-12-25). Ask again once v2 is installed.
The README leaves it out until then.

### M-160 · P2 · untested · the Quit button of the Activity page
`tests/processes_test.cpp` ends its own child, refuses essential programs and a number that now belongs to another process.
UNVERIFIED: the click itself. The rig shows the director's real programs, so nothing presses Quit there. Try it on a spare window.

### M-158 · P2 · untested · notification card, list and cameras on the real desktop
Checked in the rig 2026-12-25: one line, open, actions, push away, cross, Clear, a film on one of two monitors, 45 s of ASan stress.
Cameras: two fake PipeWire nodes, the choice is written as `default.configured.video.source`.
UNVERIFIED: a real camera, which apps follow the choice (those that open `/dev/video0` themselves cannot), glass behind the card.

### M-159 · P3 · untested · weather page: the click on °C / °F, and the city search without a network

### M-157 · P0 · bug · 50 findings of a full read are in `misfits.md`
Found: 2026-12-25, audit of commit `059c5ff` asked for by the director. Nothing is fixed yet, and only MF-01 was seen running.
Each gets its own M-number here when work on it starts. First: MF-01 (settings overwritten), MF-02 (saved Wi-Fi networks deleted).

### M-156 · P2 · design · UI review of every page, asked for by the director
Found: 2026-12-25, lead, from 15 screenshots at scale 1 and 2.
Fixed on `visuals`: the muted speaker was half erased by its slash and changed size; the popup said "100%" with a bright ring while muted, and
was 33 px wider than the clock with nothing in the middle; the calendar's title stood 6 px off the other pages; one message was centered.
Still open, each with its own roadmap item: secondary text over bright windows (M-055, `contrast`); names cut at 80 px in the Wi-Fi and Bluetooth capsules (M-056, `wifi`); old README pictures (M-121).

### M-155 · P2 · untested · choosing real sound devices
Found: 2026-12-25, lead. Seen in the rig with invented outputs and microphones: choosing, both mutes, unplugging the one in use, none at all, rapid
clicks under ASan. UNVERIFIED on the director's HyperX, HDMI and digital output, with a real stream moving over, and with Bluetooth.

### M-153 · P3 · untested · fullscreen with real games and films
Found: 2026-12-25, lead. Seen in the rig with a terminal made fullscreen: two monitors, one, workspace changes, a monitor removed, 8 quick
switches under ASan. UNVERIFIED: a game that owns the display directly, tearing, hyprglass, mirrored monitors, niri and Sway (nothing happens there).

### M-154 · P3 · gap · with one monitor the volume popup does not show over a fullscreen window
Found: 2026-12-25, lead. As in v1. On two monitors it appears on the free one.

### M-151 · P2 · untested · scrolling and muting on real hardware
Found: 2026-12-25, lead. Seen in the rig with a virtual sink and pointer: one notch is 5 %, fast notches add up, middle click mutes, and the
stretch at both ends, also under ASan. UNVERIFIED: a real sound card, where mute is written to the card's route; a touchpad.

### M-152 · P3 · gap · volume keys do not stretch the pill at 100 %
Found: 2026-12-25, lead. Hyprland's keys call `wpctl`; at the limit nothing changes, so the island hears nothing.

### M-147 · P1 · perf · the open player costs 4.5 % with a loud, busy tone, budget 2 %
Found: 2026-12-25, lead, v1.0.0 baseline in the rig, twice 4.50 % and 134 wakeups/s (`PERF.md`). Related: M-008, M-037, M-138. Roadmap item 4.
Traced 2026-12-25 with a sampler inside the process (`build/rig/prof.c`): 50 % of the time is in `GpuSurface::present`, most of it NVIDIA's
driver reading the clock in a loop inside the buffer swap. That is the unknown caller of M-008. The rig's headless Hyprland does not offer
`wp_linux_drm_syncobj_manager_v1`, the director's session does. Without it the driver most likely waits for the GPU at every swap, so the
number follows the clocks of the machine. In turns, 10 s each: v1 1.90 and 1.90 %, v2 1.80 and 2.00 %. No code was changed.
UNVERIFIED: the cost on the real desktop, where the wait should be gone. 

### M-148 · P3 · perf · a short sample after a pause reads 1.0 to 1.2 % CPU
Found: 2026-12-25, lead. Probable cause, not traced: the pill drops the cover 8 s after a pause and springs to its new width at 240 Hz.
The settled pill read 0.05 % in 20 s. Wait 10 s before measuring.

### M-149 · P3 · gap · a closed settings window stays as a dead process under the island
Found: 2026-12-25, lead: `angland-setting <defunct>` under the director's running v1, two at one time and one later. Harmless:
`control.cpp:211` collects them, but only when the island starts the next program.

### M-150 · P3 · gap · docs still describe judges, phases and merging into main
Found: 2026-12-25, lead. `docs/JUDGES.md`, `docs/PLAN.md` and the flow in `docs/GIT.md` are older than the v2 rules in CLAUDE.md, which win.

### M-140 · P1 · untested · notifications of real apps
Found: 2026-12-25, lead. Tried with `notify-send` in the nested session only: text, buttons, critical, replaced, withdrawn, hidden,
behind a panel, interrupted by the volume. UNVERIFIED: Discord, browsers, Spotify, and whether their names match their windows for the
mark on the workspace.

### M-141 · P2 · gap · a missed notification cannot be read again
Fixed 2026-12-25 on `inbox`: the Notifications page (`angland inbox`), seen in screenshots with three missed ones.
Found: 2026-12-25, lead. Only the workspace stays marked. A list would have to live in memory only, as the rules ask.

### M-142 · P3 · gap · apps whose icon is only an SVG show a bell
Found: 2026-12-25, lead. The island has no SVG reader, and a new dependency needs the director's yes.

### M-143 · P2 · untested · one island on two real monitors
Found: 2026-12-25, lead. Seen with two virtual 1080p monitors. UNVERIFIED with different scales and refresh rates.

### M-144 · P3 · gap · workspaces are marked on Hyprland only
Found: 2026-12-25, lead. niri and Sway report urgent windows too, through other messages.

### M-145 · P3 · gap · WebP, AVIF and JPEG XL wallpapers are not listed
Found: 2026-12-25, lead. stb_image cannot read them, though `awww` can show some.

### M-146 · P3 · perf · up to 9 MB more after opening the wallpaper page many times
Found: 2026-12-25, lead. 40.5 MB fresh, 43.4 after one visit, 49.7 from the tenth on and no further. All of it is the NVIDIA driver's
texture pool (`nvidiactl` in smaps); the island's own heap stays at 7.7 MB. Keeping the textures from visit to visit might avoid it.

### M-139 · P2 · bug · with a sign lit, the whole pill stood on half pixels
Found: 2026-12-25, lead, zooming into the thin bars. A dot and its margin were 17 px, so outline, icons and cover were blurred by half a
pixel. Fixed the same day: 18 px, and Glance's row starts on a whole pixel. Seen with one dot; waiting for the test-engineer.

### M-138 · P2 · perf · the visualizer page costs 3.1 to 3.4 % with loud music and the glass, and rest is 1 MB over
Found: 2026-12-25, lead, `scripts/perf.sh` in the rig, 240 + 120 Hz, hyprglass loaded, 8 s each in turns with the build of `glance`:
3.25 and 3.12 % before, 3.37 and 3.12 % after, so not new (M-037). One 12 s sample read 4.16 %. Time with cover and date: 0.00 %.
Memory at rest 41.0 MB, budget 40; the new build is about 1.4 MB above `glance`.

### M-134 · P2 · design · the rim turned white over a bright wallpaper
Found: 2026-12-25, by the director. Cause: hyprglass's bevel at 1.0 and fresnel at 0.53 with Liquid at 100, on top of our own edge light.
Changed: bevel 0.16, fresnel 0.14, edge light 0.3, and the outline is no longer a staircase. Compared in the rig with the director's settings over a light gray. Waiting for
the director's eye on the real desktop.

### M-135 · P2 · bug · an updated island kept the old glass until Hyprland reloaded
Found: 2026-12-25, lead. The stamp held the sliders, not the recipe. Fixed the same day with `k_recipe`. Waiting for the test-engineer.

### M-136 · P3 · gap · closing the player while paused fades the artwork instead of sending it back
Found: 2026-12-25, lead. The clock page takes the artwork only while something plays, so a paused player has nowhere to send it.

### M-137 · P3 · untested · the time beside the music at midnight
Found: 2026-12-25, lead. The change of a minute was seen; the change of the date, and of the width from 12:59 to 1:00, was not.

### M-130 · P1 · untested · no real device was connected or unplugged for the alerts
Found: 2026-12-25, lead. The director's devices were identified right while they stood there (DualShock 4, AirPods Pro, AirPods,
HyperX headset and keyboard, Logitech receiver), but none was disconnected without asking. The Bluetooth path ran against a mock
BlueZ and UPower: late battery, two halves, a stranger, devices from before the start. UNVERIFIED: a real USB plug, the jack, a real reconnect.

### M-131 · P1 · untested · the battery of AirPods was never read from real ones
Found: 2026-12-25, lead. `AirPods::Link` is written after LibrePods' notes, which were made with AirPods Pro 2; none were connected here.
Tested: packets, truncated ones, a peer that hangs up or stays silent, and an address nobody has (no number, socket closed).
To check: connect the director's AirPods Pro and AirPods; the ring has to agree with an iPhone.

### M-132 · P2 · bug · a battery level that came after the device was never shown
Found: 2026-12-25, lead, with the mock BlueZ. `tell()` stored the level before it announced it, so it looked like old news.
Fixed the same day in `system_bus.cpp`; seen in the rig. Waiting for the test-engineer.

### M-133 · P3 · gap · a killed build leaves empty object files that ninja takes for finished
Found: 2026-12-25, lead: 51 files of 0 bytes in this worktree, then "undefined reference". Cure:
`find build/release-gcc \( -name '*.o' -size 0 -o -name '*.a' \) -delete`.

### M-124 · P3 · gap · the cover in Glance fades when the player opens, it does not travel
Found: 2026-12-24, lead. Glance has its own cover and bars; only the music page hands its pair to the player (`MusicParts`).
DESIGN section 1 wants shared elements to travel.

### M-126 · P2 · perf · music in Glance is over the CPU budget on two monitors
Found: 2026-12-24, lead, `scripts/perf.sh music 12` in the rig, GLES, 240 + 120 Hz, on a desktop in use.
What happens: 2.75 % with all seven items, 1.67 % for the music page with the same song, budget 2 %. Paused 0.20 %. Memory
45.2 to 46.5 MB in all three, budget 45 (see M-007). Cause: each of the 30 frames per second draws the whole row, twice (M-037).

### M-127 · P2 · perf · Glance resized the island nearly every second
Found: 2026-12-24, lead, measuring M-126: 3.80 % with paused music, 0.10 % without CPU and memory.
Cause: 9 % and 10 % are not equally wide, so the pill sprang to a new width at 240 Hz on every such change.
Changed: both readings stand in a cell for two digits. No new width in 20 s, 0.20 % paused. Waiting for the test-engineer.

### M-128 · P3 · assumption · 1354 bytes are leaked once, inside libdbus and the graphics driver
Found: 2026-12-24, lead, ASan build. The build of `weather` leaks the same five blocks, so they are older than Glance's new items.
The caller of `dbus_pending_call_block` is not identified: the trace ends in the library.

### M-125 · P2 · untested · Glance with a real player, and no judge has seen the new items
Found: 2026-12-24, lead. Date and time, volume and music were watched in the nested session with a fake player and a test song.
Not seen: midnight, a real browser or Spotify, the glass of the real desktop behind them.

### M-122 · P2 · untested · the weather after waking from sleep
Found: 2026-12-24, lead. The kernel cancels the timer on resume and the island loads 5 s later. The computer was not put to
sleep for the test, so this path is UNVERIFIED on a real suspend. Everything else was watched in the nested session.

### M-123 · P3 · gap · the weather does not notice that the network came back
Found: 2026-12-24, lead. After being offline it tries again after 1, 2, 4... up to 30 minutes, or when its page opens.

### M-120 · P3 · design · lyrics are shown nowhere, but their code is still built
Found: 2026-12-24, lead. The director wants no text in the pill, and that was the only place for them. Lookups are switched off;
the providers in `src/lyricsmpris` stay until the director says whether lyrics come back somewhere.

### M-121 · P3 · gap · README pictures show the old bars and times
Found: 2026-12-24, lead. `docs/images/hero.png` and `states.png` were taken before the pill bars and the total time.

### M-116 · P1 · bug · the player shows no progress for some browser pages
Found: 2026-12-24, by the director; cause found by the lead before any fix.
Not the units: Position, `mpris:length` and `Seeked` are all microseconds and converted right, and a normal track advances.
Cause: Firefox 161 reports `Position 0` and leaves out `mpris:length` while a page has two media elements playing, plays an
endless stream, or cleared its position state (all three reproduced in the rig with test pages; one element is fine). The
director's own Firefox was in that state. The player then draws 0:00 without a fill, and starts again at 0:00 each time it is
opened. MPRIS has no other source for the number, so it has to say "unknown" and not 0:00.
Changed: `take_position()` notices a stuck 0 and the player shows `--:--` instead of a false 0:00 (`tests/position_test.cpp`, and
the three test pages in the rig). The number itself has to come from the browser. Waiting for the test-engineer.

### M-117 · P2 · gap · Position is read once per opening, so a wrong estimate stays wrong
Found: 2026-12-24, lead. `position_resync_interval_` is 0. Firefox also floors Position to whole seconds, so a plain re-read
would pull the bar back by up to a second.
Changed: read once a second while the open player plays. Seek, drag, pause and skip match the bus in the rig. Waiting for the
test-engineer.

### M-118 · P3 · bug · a skip in Firefox drops the length for 50 to 85 ms
Found: 2026-12-24, lead, watching the bus. The metadata comes at least twice, first without `mpris:length`; the bar must not
lay itself out for a track without an end in between.
Changed: the bar waits 300 ms for a length before it shows a track without one. Waiting for the test-engineer.

### M-119 · P3 · untested · no judge has reviewed music, visualizer, icons, weather and devices
Found: 2026-12-24, lead. The judges run as subagents and nobody asked for those; the lead checked the work alone.

### M-107 · P3 · bug · one warning for every try during an outage
Found: 2026-12-23, calendar branch, after seven hours without the test server: 36 equal lines
Where: `src/app/calendars.cpp`, `finish()`
Changed: only a new kind of failure is logged. Three more tries in a row added no line. Waiting for the test-engineer.

### M-106 · P2 · perf · opening the calendar often takes a resting island over 40 MB
Found: 2026-12-23, calendar branch, 200 times open and closed in the test rig (GLES, NVIDIA)
Where: `/dev/nvidiactl` mappings, 4 MB after the start and 16 MB from about the 100th opening on, then flat
What happens: PSS at rest goes from 30.4 to 42.5 MB without a calendar and from 32.1 to 45.1 MB with three, so it is not the
events. A shorter run of the build without this branch (16 openings) grew as much as this one without calendars. Private
anonymous memory grew by 1.0 and 1.2 MB in 200 cycles; the budget says less than 1 MB. Not looked into any further; Intel
and AMD are UNVERIFIED.

### M-105 · P2 · untested · no real calendar was ever loaded
Found: 2026-12-23, calendar branch
Where: `src/backend/calendar/`, `settings/qml/CalendarsPage.qml`
What is open: everything was tested with invented calendars from a local https server. UNVERIFIED: a real Google, iCloud and
Outlook link; the wording of their settings pages, written from memory; whether they send an ETag (without one, each refresh
downloads the whole file again); how long they take to show a new event in the file.

### M-104 · P2 · bug · a helper called `read_json` was never called
Found: 2026-12-23, calendar branch, `calendar_feed_test`
Where: `src/backend/calendar/accounts.cpp`
Cause: with a `glz::` type as argument the compiler also finds `glz::read_json`, which fits better and returns the error, so
true meant failure and every calendars.json was "broken". Our own code must not reuse glaze's function names.
Changed: it is called `read_value`; the test covers it.

### M-103 · P3 · gap · the HTTP user agent changed for lyrics and covers too
Found: 2026-12-23, calendar branch, making `Http` serve calendars
Where: `src/lyricsmpris/detail/http.cpp`
What happened: the shared client now calls itself "Angland/1.0" instead of "Angland-lyricsmpris/3.0". No lyrics server was
asked with the new name, so whether one of them treats it differently is UNVERIFIED.

### M-102 · P3 · gap · repeat rules that are not understood show only their first date
Found: 2026-12-23, calendar branch, writing the parser
Where: `src/backend/calendar/recurrence.cpp`, `ics.cpp`
What happens: HOURLY and finer, BYWEEKNO, BYYEARDAY, BYHOUR, BYMINUTE and BYSECOND are not expanded, and an override with
`RANGE=THISANDFUTURE` changes only its own date. Google, iCloud and Outlook do not write any of these from their own editors
as far as known (assumption, not checked against real exports).

### M-101 · P2 · bug · a group without a height forgets where it is
Found: 2026-12-23, calendar branch, the day's events were drawn over the month's title
Where: `src/scene/`, `create_group()` with a `Frame` that leaves out `height_`
Cause: the default size is the largest float; `place()` adds half of it to the position and takes it away again, which
rounds the position to 0. Nothing warns about it.
Changed: the calendar gives a height of 0. The trap itself is still there for the next view.

### M-100 · P2 · bug · a deleted file in the config folder went unnoticed
Found: 2026-12-23, calendar branch, removing calendars.json in the test rig
Where: `src/config/config.cpp`, `init()`
Cause: the second `inotify_add_watch` is on the same folder unless config.json is a link, and replaces the first mask.
Changed: `IN_MASK_ADD`. The month emptied and the status file was gone within 0.8 s of the removal. Waiting for the
test-engineer.

### M-094 · P3 · gap · the running clock inside the pill has no caller any more
Found: 2026-12-23, ui-engineer (liquid). `StatusItems::set_clock`, its ring, digits and stopwatch glyph are never used since the
ball shows the time. Kept on purpose until the lead decides; deleting them takes about 90 lines out of `status_items.*`.
Done 2026-12-23: deleted by the lead.

### M-093 · P2 · untested · the drop on a real screen and on other compositors
Found: 2026-12-23, ui-engineer (liquid). All checks ran in the nested Hyprland with captures. Not seen: the motion by eye on a real
display, and the blur strips of `Liquid::get_boxes` on a compositor whose blur ignores alpha (only unit tests cover them).

### M-092 · P3 · bug · a 640 px lyrics page with both dots is wider than the surface under the pointer
Found: 2026-12-23, ui-engineer (liquid), while fitting the ball. Calculated, not seen: 640 + 31 px for two dots, times 1.03 for
the hover, is 691 px; the surface has 680. With one dot it is 679 and fits. The ends would be cut off by 5 px each.
Not from the ball: with a ball out, pages stop at 528 px, which leaves room for two dots, the hover and the ball.
2026-12-24: the music page is 140 px now, so this can only happen to Glance.

### M-091 · P1 · bug · a wide page and a ball emptied the texture pool
Found: 2026-12-23, ui-engineer (liquid), a very long title on the lyrics page, a dot, then `angland timer 9m`
What happens / what should happen: "No room for a 373*15 texture"; the title vanished. The page should only get narrower.
Cause: `make_room_for_ball()` compared the width with its signs to a limit without them, so it rebuilt the page from inside
the rebuild until the pool was empty. Never merged anywhere.
Fix: it rebuilds once, when the room is taken (branch `liquid`).
Evidence: `build/shots/wide.png` and an empty error log after the fix.

### M-090 · P2 · bug · the camera and microphone dots jump onto the clock while a panel opens
Found: 2026-12-23, ui-engineer (liquid), slow-motion film of the pill growing into the player with a camera in use.
Where: `src/scene/layout.cpp` centers every ghost, `take_ghosts` in `src/app/state_manager.cpp`. Came with the dots of `foundation`.
What happens / what should happen: for 90 ms the fading dot lies over the time; it should fade where it was.
Cause: the signs are a node of their own, without width beside the clock. As a ghost it was centered by itself.
Fix: the old page fades as one group of the island's width (branch `liquid`).
Evidence: `build/shots/music_in.png` before; after the fix see the report of the branch.

### M-068 · P3 · untested · timer on a real suspend, a stopwatch over one hour, and the sound by ear
Found: 2026-12-23, ui-engineer (timer). The rig cannot suspend the machine; the chime was only measured from a recording.

### M-067 · P3 · perf · one or two wakeups per second at rest since the camera sign was merged
Found: 2026-12-23, ui-engineer (timer), `cost.sh` in the rig while a program was using the camera
Evidence: `privacy` build, without timer code: 2 wakeups/s; `timer` before that merge: 0. Which descriptor wakes it was not looked up,
nor whether it stops when the camera is free.

### M-066 · P1 · bug · the island crashed when it quit while a page was fading out
Found: 2026-12-23, ui-engineer (timer), `angland wifi` twice, then `angland quit` within 0.1 s
Evidence: `timer` release: segmentation fault in 3 of 3 runs, `sg_destroy_view` from `Context::~Context` in `exit()`. ASan builds stop at
`Assertion '_sg.valid'`: 4 of 8 runs of `timer`, 5 of 8 of `privacy`, which has no timer code. The release build of `privacy` exited
normally 3 of 3 times, by luck.
Cause: `StateManager::stop()` ended the page on show but not those fading out; their textures were freed after the renderer.
Fixed on `timer`: `stop()` destroys what is left. Waiting for the test-engineer.

### M-065 · P1 · bug · opening the timer over the Wi-Fi page could end the island (same limit as M-051)
Found: 2026-12-23, ui-engineer (timer), ASan build switching quickly between Wi-Fi and the timer: `IMAGE_POOL_EXHAUSTED`, exit.
Cause: a page that fades out keeps its textures. Wi-Fi has up to about 96, the timer's wheels, presets and tabs about 27, the
pool had 128. The release build passed the same script, so this depends on timing and on how many networks are near.
Fixed by 757ecec on `foundation` (pool of 512, no exit when full). Waiting for the test-engineer.

### M-064 · P3 · process · M-052 was found and fixed twice
Found: 2026-12-23, ui-engineer (timer), merging `foundation`: both branches had fixed `is_inside()`. The version of `foundation` is kept.

### M-063 · P2 · bug · the clock can be wrong for up to a minute after the computer slept
Found: 2026-12-23, ui-engineer, while choosing a clock for the timer
Where: `src/backend/timer.cpp` uses CLOCK_MONOTONIC, which stands still during suspend; `clock_view.cpp` and
`control_center.cpp` wait "until the next minute" with it.
What happens: read in the code, not reproduced. After waking, the pill shows the old time until the rest of that minute has
passed. The timer and the stopwatch are not affected: they have their own CLOCK_BOOTTIME timerfd.

### M-062 · P2 · gap · the timer's alert cannot be seen over a fullscreen window
Fixed 2026-12-25 on `fullscreen`: screenshots in the rig show the alert over a fullscreen window on one and two monitors.
Found: 2026-12-23, ui-engineer
Cause: the island is on the `TOP` layer, below fullscreen windows. The chime still plays. Moving to `OVERLAY` for the time of an
alert would fix it, but must not cover games or films for anything less.

### M-061 · P3 · design · the signs had half of their margin on the right of the pill
Found: 2026-12-23, ui-engineer, first screenshot with a running timer
Where: `status_items.cpp`: the row was centered, so `k_end` was split between both sides: 5 px from the digits to the edge.
Fixed on `timer`: the row starts at the left; 9 px behind a badge, 14 px behind digits.

### M-060 · P2 · gap · Silent did not silence the timer
Found: 2026-12-23, ui-engineer (timer): Silent had no state in the base of this branch (M-004).
Fixed after merging `modes.hpp`: the chime asks `Modes::is_silent()` when it starts. Waiting for the test-engineer.
Open: turning Silent on while it already rings does not stop the sound; Stop does.
### M-080 · P1 · untested · nothing of branch `shortcuts` has run in a compositor
Found: 2026-12-23, systems-engineer. Starting the test rig was not permitted, and Hyprland has no headless mode of its own.
What is UNVERIFIED: that Hyprland accepts the exact requests and the keys fire; binds after `configreloaded`; the shortcut inhibitor
while recording; `angland glance`; the resting page at start and live; dragging to Glance (left, by reading `swipe_view.cpp`);
idle CPU. Checked instead: a fake Hyprland socket (`tests/shortcuts_test.cpp`), the settings window drawn offscreen.
To close: run `build/shots/live_check.sh` in a rig named `shortcuts`; it does all of these in one go.

### M-081 · P2 · untested · keybinds with a hyprland.conf
Found: 2026-12-23, systems-engineer
What happens: without a Lua config the island sends `keyword bindd` and `keyword unbind`. Only the fake socket has seen them. There a
bind of ours that shares its keys with a later foreign one cannot be removed alone, so it stays until the next reload.

### M-082 · P3 · gap · binds made with a key code are not seen as a conflict
Found: 2026-12-23, systems-engineer, writing the conflict check
What happens: a bind on `code:28` has no key name in `j/binds`, so ours on the same key is added and both fire.

### M-083 · P3 · gap · keybinds stay away if Hyprland does not answer after a reload
Found: 2026-12-23, systems-engineer
What happens: no answer within 150 ms changes nothing and is not tried again before the next reload, config change or start.

### M-084 · P2 · design · keybind requests run on the frame loop
Found: 2026-12-23, systems-engineer. CLAUDE.md forbids blocking calls there; the lead allowed small ones with a timeout.
Measured with the fake socket: 0.3 ms for five binds next to 150 others; 150-160 ms once if the compositor hangs. The real
Hyprland is not measured. It runs only at start, on exit, after a reload and when the keybinds change.

### M-085 · P3 · untested · settings screenshots without blur and masks
Found: 2026-12-23, ui-engineer
What happens: the offscreen shots use Qt's software renderer. The wallpaper preview and the shelf icons of Glance are missing in them,
so those were not seen in dark and light. The rest of every page was.

### M-086 · P3 · bug · reloads were ignored when Hyprland refused the blur rule
Found: 2026-12-23, systems-engineer, reading `compositor_effects.cpp`: `start()` closed the event socket when `apply()` failed.
Then a changed window gap was missed, and keybinds would have been lost on a reload. Also `connect_unix()` set its timeouts only after
connecting, where a full backlog can block. Both changed in 3f3a26c, not seen failing. Waiting for the test-engineer.

### M-087 · P3 · design · "Pill shows" can differ from the pill
Found: 2026-12-23, ui-engineer
What happens: the setting says what the pill shows at start and when it is changed. Dragging the pill or `angland glance` does not write it
back, so the page can say Time while the pill shows Glance.

### M-088 · P2 · gap · a test command could have reached the real session
Found: 2026-12-23, systems-engineer. It started the rig, sourced `env.sh` and sent binds without checking that the first two had worked.
It was blocked before anything ran. `live_check.sh` checks before every `hyprctl` that the process behind the signature runs the rig's
config file, and refused the real session with a forged `env.sh`.

### M-089 · P3 · gap · the README's own bind lines collide with the default keybinds
Found: 2026-12-23, systems-engineer
What happens: README tells people to bind SUPER+SHIFT+M, C and F by hand. Whoever did sees "Your Hyprland config uses these keys" for
three defaults (their own binds keep working). README belongs to the lead: say that the lines can go.

### M-037 · P1 · perf · playing with the player open is over 2 % on two monitors
Found: 2026-12-23, ui-engineer, `scripts/perf.sh music 15` in the rig, GLES, 240 + 120 Hz
What happens: 2.4-2.8 % on two monitors, the same as `look` (2.3-2.6 %) run in turns with it; 1.87 % on one (one run). While other
builds loaded the machine both read higher, up to 3.8 %. Paused 0.00-0.05 %. Measure again on a quiet machine.
Cause: drawing every frame twice. Test builds: leaving out all bar and time work saves about 0.1 %; drawing only the bars still
costs 1.9-2.0 %; 24 fps instead of 30 costs 2.2 %. Expanding only the monitor under the pointer (M-027) would fix it.

### M-036 · P3 · untested · visualizer colors with real songs
Found: 2026-12-23, ui-engineer
What happens: the ramp was tuned with a synthetic pop loop: -32 LUFS white, -14 LUFS green, -7.6 LUFS red all the
time. Streams at -14 LUFS should be green; a loud master played from a file stays red. Not checked with real songs.

### M-035 · P3 · perf · lyrics page redraws at 30 fps in silence
Found: 2026-12-23, ui-engineer, reading the code
Where: `src/app/views/swipe_view.cpp`, `on_tick()`. `Widgets::set_bars` now returns false when the bars rest and
`Spectrum::set_sound_listener` wakes a sleeping view; the player uses both, this page does not yet.
Changed: 2026-12-25, the pill's pages do now: 0.6 % instead of 3.8 % in silence, which is the capture. Waiting for the test-engineer.

### M-034 · P3 · gap · artwork, title and bars fade in when the player opens
Found: 2026-12-23, ui-engineer
What should happen: DESIGN sections 1 and 7, they travel from the lyrics page. Needs shared nodes across views in the state manager.
Also skipped: the title scrolling once on open (it is elided).
Changed 2026-12-24: artwork and bars are shared nodes (`MusicParts`) and travel both ways, also when reversed halfway (filmed in
the rig). The title still does not scroll. Waiting for the test-engineer.

### M-033 · P3 · gap · `fill` and `fill_hover` have no shared token file
Found: 2026-12-23, ui-engineer
Where: `music_player.cpp`, `cc_wifi.cpp`, `cc_bt.cpp`, `sysinfo.cpp` each define their own copy.

### M-032 · P3 · design · Spotify heart is dim for good without the extension
Found: 2026-12-23, ui-engineer
What happens: kept from the base: it shows for any Spotify track and works only after `angland-spotify-setup`. Hide it instead?

### M-031 · P3 · gap · empty player is as tall as a full one
Found: 2026-12-23, ui-engineer
Where: `StateManager` reads the constant `MusicPlayerView::k_height`. "Not Playing" is centered in 148 px; DESIGN section 3 says
height follows content.

### M-030 · P1 · bug · dragging the progress bar ends at the first move
Found: 2026-12-23, ui-engineer; the base at e1dd48c does it too
Where: `src/app/API.cpp`, `sync_drag_padding()`: the surface grows, the compositor sends a leave, the drag is cancelled.
Evidence: dragged to 2:39 of 3:34, `SetPosition` got 88 s (base: 87 s for 150 s). With both paddings set to 0 in a test copy it got
159.467 s, exactly the expected value. The fixed surface of 5568fd0 fixes it: retested after the merge, it sent 158.279 s. The track
measured in the screenshot (left 824, width 265) gives (1020 - 824) / 265 * 214 s = 158.279 s. To close: the test-engineer repeats the drag.

### M-057 · P3 · untested · password prompt at the new panel width
Found: 2026-12-23, ui-engineer (controls)
What happens: the Wi-Fi password field takes its width from the panel now (340 instead of 408 px). It was not opened, because
that means clicking a real network. The same goes for the slide of the Wi-Fi and Bluetooth switches.

### M-056 · P3 · design · long names are cut early in the Wi-Fi and Bluetooth capsules
Found: 2026-12-23, ui-engineer (controls), looking at the new Control Center
Where: `src/app/views/control_center.cpp`, `k_link_text`: 80 px, about 11 letters; the pages behind them show the full name.

### M-055 · P2 · design · secondary text is hard to read over a white window
Found: 2026-12-23, ui-engineer (controls), panels over a white background with the default 55 % tint
What happens: white at 64 % on that grey is about 2.9:1 (computed), so dates, weekends and notes miss 4.5:1. The readability
floor in DESIGN section 6 only counts full white. Affects every page.

### M-054 · P3 · untested · brightness bar and battery ring on real hardware
Found: 2026-12-23, ui-engineer (controls): this machine has no backlight and no system battery
What happens: both were only seen in a throwaway build whose `SysInfo` returned made-up values (60 %; 82, 47 charging, 9 %).

### M-053 · P3 · gap · timers do not count the time the computer sleeps
Found: 2026-12-23, ui-engineer (controls), reading `src/backend/timer.cpp` (`CLOCK_MONOTONIC`) for the calendar's midnight
What happens: a calendar left open over a suspend marks the old day until the sleep-free time to midnight has passed; closing
and opening it corrects it. The clock has the same gap, for up to a minute. A boottime or realtime timerfd would fix both.

### M-052 · P2 · bug · hit testing a round node could break the rule of std::clamp
Found: 2026-12-23, ui-engineer (controls), ASan build with the pointer over a round button while it shrinks under a press
Where: `src/scene/input.cpp`, `is_inside()`: with a radius of half the width, `x + r` can round to more than `x + w - r`.
libstdc++ aborts in the debug build; the release build has undefined behavior that happens to be harmless.
Fixed in the same commit: the upper bound is never below the lower one. Waiting for the test-engineer.

### M-051 · P1 · bug · the island exits when a page holds more than about 120 textures
Found: 2026-12-23, ui-engineer (controls), turning a calendar page whose days were 31 text nodes each
Where: `src/graphics/texture.cpp`, `create()`: `Log::fatal` when sokol's image pool is full. The pool has its default size of
128, and every text node owns one image. The Bluetooth and Wi-Fi pages create 24 rows with 3 to 4 images each.
What should happen: a missing texture, not a dead island; or a larger `image_pool_size` in `renderer.cpp`.
The calendar now draws a month into one texture.
Changed 2026-12-23: the pool holds 512, and a texture without room stays empty instead of ending the island. A throwaway
build with 24 slots opened every page, skipped 141 textures and kept running. Waiting for the test-engineer.

### M-050 · P3 · bug · the test rig can start with an empty WAYLAND_DISPLAY
Found: 2026-12-23, ui-engineer (controls), starting the rig
Where: `build/rig/up.sh` (not in git): it reads `hyprland.lock` as soon as the socket exists; Hyprland writes the display name
a moment later, so `env.sh` got `WAYLAND_DISPLAY=`. Wait for the second line of the lock file. Only this rig's `env.sh` was fixed.

### M-078 · P3 · untested · one recording in 120 had no orange sign after 0.7 s
Found: 2026-12-23, systems-engineer, starting and stopping `pw-record` in the rig while other builds ran
What happens: 1 of 120 screenshots taken 0.7 s after the start showed no sign. The cause is not known. It did not come back in
80 more starts; in 25 timed ones the sign came after 337-484 ms and left after 237-329 ms.
Lead, same day, after the merge: 62 more starts with `build/rig/micloop.sh`, half of them at load 24, no miss. Still unexplained.

### M-077 · P3 · gap · two test traps: the install prefix and the pulse socket
Found: 2026-12-23, systems-engineer
What happens: `cmake --preset release-gcc -DSOMETHING=ON` without `-DCMAKE_INSTALL_PREFIX` sets the prefix back to `/usr`; the
next `cmake --install` was refused there, nothing was written. In a rig `pipewire-pulse` takes the desktop's socket path from
`XDG_RUNTIME_DIR`; it found it in use and gave up. Give it its own `server.address` in the rig's `pipewire-pulse.conf.d`.

### M-076 · P3 · gap · a missing PipeWire is retried every 2 s
Found: 2026-12-23, systems-engineer, reading `src/backend/sysinfo/pipewire.cpp`, `schedule_reconnect()`
What happens: a timer runs for as long as no PipeWire answers. "Idle means idle" asks for a watch on its socket instead.

### M-075 · P3 · gap · an app can hide its recording from the orange sign
Found: 2026-12-23, systems-engineer, by design
What happens: level meters such as pavucontrol's are known only by `stream.monitor = true`, which every app sets for itself;
the same goes for `node.link-group`. The sign informs, it does not protect. The same holds for an app that runs `pipewire` itself to read the camera.

### M-074 · P2 · untested · what the rig cannot show about camera and microphone
Found: 2026-12-23, systems-engineer
UNVERIFIED: `angland mic` on a real sound card (it writes the card's route, the rig has only virtual microphones); turning a
real camera on and off (only one that was already on was read); a libcamera camera; plugging a real camera in and out;
an app of another user or in a container; Vulkan.

### M-073 · P3 · assumption · an open camera counts as a used one
Found: 2026-12-23, systems-engineer, `src/backend/privacy/camera.cpp`
What happens: the kernel does not tell others whether a device streams, only who has it open. An app that keeps it open without
streaming gets a sign: a false sign is better than a missing one. Not seen: a container with a device node of its own, and
a hidden process (another user's) that had the camera before the island started, or while a second app closes it.
A real open that inotify merges into a known burst of probes shows up to 30 s late.

### M-072 · P2 · gap · mute buttons inside apps are invisible
Found: 2026-12-23, systems-engineer
What happens: an app that mutes itself may keep its stream running and send silence; that looks like any recording, so the
sign stays orange. Checked with a PulseAudio client: when it corks its stream the sign goes away, and comes back later.
Muting only the app's stream in a mixer also stays orange. What Discord's own button does is UNVERIFIED (the user was on a call).

### M-071 · P2 · gap · the volume HUD hides the camera and microphone signs
Found: 2026-12-23, systems-engineer, muting the rig's sink while a camera was in use
Where: `StateType::Osd`; also every expanded page and the hidden island. The signs belong to the collapsed page only.
What happens: for about 1.5 s after a volume key there is no sign, although the camera is on.

### M-070 · P1 · perf · an app that probes the cameras every 3 s cost 0.40 % CPU
Found: 2026-12-23, systems-engineer, real desktop with Discord on a call: each 3 s ten opens and closes in one burst
Cause: every burst started a scan of /proc, about 12 ms on its own thread. The idle budget is 0.1 %.
Fix: a burst that was looked into and changed nothing is remembered (`ProbeFilter`); the same burst again starts no scan, only
one check 30 s later. Same desktop, same probing: 0.03 % in 60 s, 1 wakeup per second. Waiting for the test-engineer.

### M-045 · P2 · bug · a surface that became ready while drawing stayed empty until the next change
Found: 2026-12-23, lead, turning "Show on all monitors" off and on from the settings app
Cause: eglSwapBuffers reads the Wayland socket. Events it queued were dispatched by prepare_events(), then poll slept.
The second monitor stayed empty for up to a minute, and an animation frame could start up to 16 ms late.
Fix: `Wayland::has_pending_work()` makes that wait return at once. Waiting for the test-engineer.

### M-029 · P3 · perf · first launch after an install holds about 50 MB more
Found: 2026-12-23, lead, measuring two monitors
What happens: with an empty NVIDIA shader cache the driver compiles our shaders in-process and keeps about 40 MB of heap
(79 MB total). From the second launch on it is 28-34 MB. Measure memory with a warm cache; look for a way to drop it.

### M-028 · P2 · untested · different scales, Vulkan and real 240 Hz with several monitors
Found: 2026-12-23, lead
What happens: both rig monitors and both of the user's are scale 1. All monitors are drawn at the sharpest one's scale;
two scale-2 monitors, 1 + 1.25 (changed live) and Vulkan with two windows ran fine; the real 240 Hz desktop still needs a run.

### M-027 · P2 · gap · all monitors mirror each other
Found: 2026-12-23, lead, by design for now
What happens: opening the player on one monitor opens it on the other too. Only the one under the pointer should expand.

### M-026 · P2 · bug · jitter: the island jumped sideways on every open, close and volume change
Found: 2026-12-23, the director, on the real desktop. Phase 0 missed it: animations were off in the nested session.
Cause: the layer surface was resized; Hyprland re-centered and animated it apart from the buffer.
Measured before: up to -105 px on close, -43 px on the volume HUD. Fixed in 5568fd0: one fixed surface, 0 off-center
frames in about 1,190. To close: test-engineer repeats `build/rig/center.py` and the director confirms on the desktop.

### M-025 · P2 · design · gap above the pill was 2 px and 22 px below
Found: 2026-12-23, the director. The reserved zone ignored `general:gaps_out`. Now `zone: -1` balances both to
`anchor_top` (10 px). A gap larger than the pill plus twice the margin cannot be balanced; it only shrinks the zone to 0.
### M-044 · P3 · assumption · the settings preview is an approximation
Found: 2026-12-23, ui-engineer, settings redesign
Where: `settings/qml/IslandPreview.qml`
What happens: blur has a fixed strength, because the real one is Hyprland's global setting. With a custom reserved height the
sample window starts exactly there, while Hyprland adds `gaps_out`. "Automatic" is drawn as the comment in `config.hpp`
describes it; at the time of writing the island on this branch did not implement `k_zone_auto` or `all_monitors` yet.

### M-043 · P3 · bug · preview edges are coarse after the window moves to a monitor with another scale
Found: 2026-12-23, ui-engineer, switching the rig from scale 1 to 2 with the window open
Where: `settings/qml/IslandPreview.qml`, the two `layer.enabled` items. Started at scale 2 it is sharp.

### M-042 · P3 · gap · README is out of date about the settings app
Found: 2026-12-23, ui-engineer
Where: `README.md`: it says Qt 6.5+ (now 6.7, for per-corner radii) and that the app bundles fonts under the OFL (Lora and its
license are removed; the app uses the installed Inter). Not edited here because the file belongs to the lead.
Fixed 2026-12-23 in README.md. Waiting for the test-engineer.

### M-041 · P3 · untested · dark and light with qt6ct or another Qt theme set
Found: 2026-12-23, ui-engineer, screenshots stayed light with a dark preference
Cause: outside GNOME and KDE Qt reads the preference only through its `xdgdesktopportal` platform theme, which Hyprland does
not select. `settings/main.cpp` now selects it unless `QT_QPA_PLATFORMTHEME` is set; then that theme decides.
Evidence so far: in the rig with the real xdg-desktop-portal and its gtk backend, `gsettings set
org.gnome.desktop.interface color-scheme` switched the open window both ways. Without a portal that has Settings it stays light.
Qt logs a harmless "Could not register app ID" warning at start.

### M-040 · P2 · bug · config file is not written atomically
Found: 2026-12-23, ui-engineer, reading `src/config/config.cpp`, `write()` and `init()`
What happens: glaze truncates the file and then writes it. A crash or power loss in between loses every setting, and a live
reload can read an empty or partial file (not seen in about 30 writes during one slider drag, polled every 0.5 ms).
Should write a temporary file next to it and rename; keep a symlinked config working. A reload should ignore a file that
does not parse. A full disk is reported (glaze checks the stream), but by then the old file is already gone.
Fixed 2026-12-23: temporary file, fsync, rename; links and read-only files are respected. Waiting for the test-engineer.

### M-022 · P3 · gap · 30 s battery poll when UPower is missing
Found: 2026-12-23, performance judge
Where: `src/backend/sysinfo/power.cpp:27`, `start_poll()`. Breaks the "no polling" rule. Inactive here because UPower runs.

### M-021 · P2 · perf · Vulkan never sleeps and misses every memory budget on NVIDIA
Found: 2026-12-23, performance judge; the lead's own samples agree
What happens: about 25 wakeups per second at idle, 20 of them from the driver's `[vkps] Update` thread, idle CPU up to 0.15 % (budget 0.1 %), and 112-115 MB in
every state. GLES has none of this and is the automatic choice. So Vulkan is not a fix for M-008 on this GPU.
2026-12-23: with two windows Vulkan had 142 wakeups per second at rest, 0.00 % CPU and 71 MB (warm cache, after unplugging monitors).
Warm cache, 2 fresh monitors: 142 wakeups per second, 0.12 % CPU, 42.3 MB; 0 off-center frames in 521.

### M-020 · P3 · gap · nothing stops two islands running at once
Found: 2026-12-23, completeness judge, from `rig` screenshots showing a second clock pill
Cause: proven for the screenshots: the lead's earlier ASan process ignored SIGINT and was still running. `hyprctl layers`
listed two layers. The lead's samples were taken before it started, and no island was running
when the judges began. The base has no single-instance guard.
Fixed in 5568fd0: a second island on the same display exits with a message. Waiting for the test-engineer.

### M-019 · P2 · gap · audio controls and panel states missing
Found: 2026-12-23, completeness judge; confirmed by the lead with grep
What happens: no mute control, output picker or input picker. No Wi-Fi forget or disconnect and no Bluetooth forget in the
UI. No text for no adapter, daemon missing or empty list. Wi-Fi rows can reorder under the pointer. Phase 5.

### M-018 · P2 · assumption · Vulkan binary was built with temporary headers
Found: 2026-12-23, completeness judge
What happens: `build/release-gcc` points at Vulkan-Headers in a temp folder that a reboot can clear; the next configure or
Vulkan build then fails. Ask the user to install `vulkan-headers`, then delete `build/release-gcc` and configure again.
Fixed 2026-12-23: the director installed `vulkan-headers`; a clean configure and build pass. Waiting for the test-engineer.

### M-017 · P2 · untested · music cost with real audio
Found: 2026-12-23, completeness judge
What happens: M-008 was measured with nearly silent output. Repeat with music playing, when the user is not on a call.

### M-016 · P1 · closed · Bluetooth pairing never asks the user
Closed 2026-12-26 on `bluetooth`: against `tools/mock_bluez.py` a number to compare, a code to type on the device, a PIN, a passkey and a device without
a code each asked first, and nothing paired before the answer (`build/rig/bt_page.sh BIN ask`, ask2, ask3, ask4). No code in the log. Real devices: M-173.
Found: 2026-12-23, completeness judge; confirmed by the lead in the code, not on hardware
Where: `src/backend/bluetooth/bluetooth.cpp`, `k_agent_vtable` and `register_agent()`
What happens: the agent registers as `NoInputNoOutput`, answers every PIN request with `0000`, rejects passkey entry, drops
codes it should display, and accepts numeric comparison without showing the number. Devices that need any other PIN or a passkey cannot pair,
and accepting unseen numbers removes the protection against a man in the middle. Phase 5.

### M-015 · P3 · gap · docs disagree on branches and GitHub setup
Found: 2026-12-23, lead, phase 0
Where: the user's first message says one branch per phase and does not mention GitHub; `docs/GIT.md`, `CLAUDE.md` and
`docs/PLAN.md` say one branch per module and create a private repo in phase 0.
What happens: work is on local branch `baseline`. No GitHub repo was created and nothing was pushed. Ask the user.

### M-014 · P3 · design · "Night Mode" label is cut to "Night M..."
Found: 2026-12-23, lead, Control Center screenshot at scale 1
Where: `src/app/views/control_center.cpp`, `k_toggle_text_max`
Gone with Inter at 13 px: "Night Mode" fits at scale 1 and 2. Waiting for the test-engineer.

### M-013 · P2 · bug · debug `quit` command crashes in exit
Found: 2026-12-23, lead, ASan run after visiting every page
Where: `src/command/command.cpp:82`, `exit(EXIT_SUCCESS)` without `Api::shutdown()`
What happens: SEGV jumping to an unmapped address during exit, so the leak check never runs: **leaks are UNVERIFIED**.
Every page visited before it gave no ASan report. The log was not kept.
Cause: not proven. Likely static destructors running after the GPU driver was unloaded.
Fixed in 5568fd0: `quit` leaves the loop instead of calling exit(). The leak check now runs: 1.6 kB in 5 one-time blocks, in libdbus and an unloaded driver module. Waiting for the test-engineer.

### M-012 · P2 · gap · slow work on the frame loop
Found: 2026-12-23, lead, reading the code
Where: `src/music/media.cpp`, `fetch_artwork()` reads and decodes local album art synchronously (up to 16 MB). Downloaded
art is also decoded on the main thread. CLAUDE.md forbids this. Not measured yet.

### M-011 · P2 · design · radius does not follow the width and height spring
Found: 2026-12-23, lead, reading the code
Where: `src/app/state_manager.cpp`, `resize()`: W and H use `Springs::k_smooth`, radius uses `Timings::k_smooth`.
What should happen: DESIGN section 7, all three from the same spring. Phase 2.
Fixed in 5568fd0: width, height and radius use one spring. Waiting for the design judge.

### M-010 · P2 · gap · no clean shutdown on SIGTERM
Found: 2026-12-23, lead, reading the code
What happens: no signal handler exists, so systemd stopping the island kills it without `Api::shutdown()`. Needed before the
IPC socket (it must be removed on exit).
Fixed in 5568fd0 with signalfd; TERM ended the ASan build cleanly after every page. Waiting for the test-engineer.

### M-009 · P1 · untested · real desktop, 240 Hz, frame pacing and glass cost not measured
Found: 2026-12-23, lead, phase 0
What happens: the baseline ran in a nested 60 Hz Hyprland without plugins, because measuring on the desktop means stopping
the user's running island. At 240 Hz animations draw up to 4x the frames. Dropped frames and input latency need a tool.

### M-008 · P1 · perf · compact music is over the CPU budget
Found: 2026-12-23, lead, `scripts/perf.sh music` on GLES
What happens: 2.5-2.8 % compact (lead), 3.25-3.30 % (performance judge) and 3.20 % in the player, against 2 %. Near-silent
input, bars at rest. About 275 wakeups per second.
Cause: partly known. 43 % of samples are in `clock_gettime`, 31-43 % in NVIDIA's EGL library, 8-11 % in our code. `__GL_YIELD=USLEEP` does not help (3.15 %). The caller of
`clock_gettime` is not identified: call-graph recording failed. The view also redraws at 30 fps when no bar has moved.
Vulkan uses 0.95 % for the same view, but about 80 MB more memory.

### M-007 · P1 · perf · memory grows about 13 MB with use and passes the 40 MB idle budget on NVIDIA
Found: 2026-12-23, lead, repeated Control Center opens; corrected by the performance judge
What happens: 35.3 MB fresh, 40.4 at 25 cycles, 44.2 at 75, 48.3 at 175, 48.6 at 500. Misses two budgets: 40 MB idle, and
under 1 MB growth in 200 cycles. After cycle 175 it still creeps by about 0.7 kB per cycle, unexplained.
Cause: mostly `/dev/nvidia*` mappings, 3 to 16 MB, in steps of about 4 MB. Our heap goes from about 6.1 to 6.7 MB. What makes
the driver keep them is not known. The lead first wrote "flat, +40 kB" from a 50-cycle window, which was too short.
ARCHITECTURE says to report NVIDIA separately; ask the user whether the budgets should exclude driver memory.

### M-006 · P2 · assumption · hyprglass can be tuned live for one layer
Found: planning, from its README only
What should happen: slider changes reach the island's preset through `hyprctl eval`. Not tested. Settle in the phase 3 spike.
Settled 2026-12-23 by the lead: `eval` does not apply presets, a config reload does. See ARCHITECTURE, Glass. Waiting for the test-engineer.

### M-005 · P2 · gap · visualizer cannot show loudness
Where: `src/backend/sysinfo/spectrum.cpp`
Bands are scaled against their own average, so quiet and loud songs look the same. Needs a separate RMS reading.

### M-004 · P2 · gap · Night toggle has no effect; Silent likely the same
Where: `src/app/views/control_center.cpp`, `Id::Night`, `Id::Mute`
The click handler only updates the toggle, and no night-light code was found in `src`.
Confirmed 2026-12-23: clicked both in a nested session. They turn blue and say "On"; the code does nothing else.
Changed 2026-12-23: Night Mode warms the screens through Hyprland's color control and is hidden where that is missing.
Checked in the test session: two monitors, 0.9 s fade, nothing sent afterwards, restored when switched off or on quit.
UNVERIFIED on the real screens. If another program (hyprsunset) holds the color control, the button still turns blue
without effect. Silent is remembered in `Modes`, but nothing makes a sound yet; the timer chime will be the first.

### M-003 · P2 · design · default tint fails the readability floor
Where: `src/config/config.hpp`, `color{"#00000044"}`
27 % black. White text on a white window is unreadable; DESIGN section 6 asks for a 54 % floor.
Fixed 2026-12-23: the default is now `#0000008c`, 55 % black. Waiting for the test-engineer.

### M-002 · P2 · gap · full-surface blur flash when hiding
Known Hyprland issue #16073. Clear the blur region before the island leaves the screen, then test it.

## Closed

### M-001 · P1 · untested · base has not been built or measured on this machine
Budgets are targets, not measurements, until phase 0 is done.
2026-12-23: release (GLES and Vulkan) and ASan build; numbers are in `docs/PLAN.md`.
Closed 2026-12-23 by the performance judge: it re-measured idle, Control Center, music, paused, growth and Vulkan with
`scripts/perf.sh` and got matching results. What is still unmeasured is in M-009 and M-017.

## Lessons
- Test in a session configured like the user's: with Hyprland animations on and the same gaps. Phase 0 switched them off and missed the worst bug.
- Set XDG_CACHE_HOME in private test sessions, or the driver recompiles shaders and memory reads 50 MB high.
- Check the state on screen before trusting a measurement. Three samples in phase 0 measured the wrong state.
- Measure growth over the full window the budget names. Short windows hide steps.
- Chain a test command to the check that it talks to the test session, never to the hope that the step before it worked.
