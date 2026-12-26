import QtQuick
import AnglandSettings

SettingsPage {
    id: page

    readonly property var about: ({
        music: {title: "Music", description: "Open or close the player"},
        timer: {title: "Timer", description: "Open or close the timer"},
        stopwatch: {title: "Stopwatch", description: "Open or close the stopwatch"},
        controls: {title: "Control Center", description: "Open or close the switches and sliders"},
        calendar: {title: "Calendar", description: "Open or close the month"},
        weather: {title: "Weather", description: "Open or close the weather"},
        wallpaper: {title: "Wallpaper", description: "Open or close the wallpapers"},
        tools: {title: "Tools", description: "Show the page of tools in the pill"},
        wifi: {title: "Wi-Fi", description: "Open or close the list of networks"},
        bluetooth: {title: "Bluetooth", description: "Open or close the list of devices"},
        sound: {title: "Sound", description: "Open or close the volume, outputs and microphones"},
        activity: {title: "Activity", description: "Open or close the list of what uses CPU and memory"},
        inbox: {title: "Notifications", description: "Open or close the list of notifications"},
        glance: {title: "Glance", description: "Switch the pill between the time and Glance"},
        toggle: {title: "Hide or Show", description: "Slide the pill away, or bring it back"},
        mic: {title: "Mute Microphone", description: "Mute it, or turn it back on"},
        settings: {title: "Settings", description: "Open this window"},
        apps: {title: "Apps", description: "Open or close the apps, and calculate"},
        power: {title: "Power Menu", description: "Open or close sleep, restart and shut down"},
        blackout: {title: "Black Screen", description: "Turn the monitors off and nothing else"}
    })
    readonly property bool isLive: visible && Window.active

    function problemOf(row) {
        switch (row.state) {
        case ShortcutStore.Taken:
            return (row.rival ? "Hyprland uses these keys for “" + row.rival + "”." : "Your Hyprland config uses these keys.")
                + (row.can_replace ? "" : " Choose others.")
        case ShortcutStore.Repeated:
            return about[row.rival].title + " already has these keys."
        case ShortcutStore.NeedsModifier:
            return "Super, Ctrl or Alt has to be part of it."
        case ShortcutStore.Invalid:
            return "These keys don’t exist. Record them again."
        case ShortcutStore.Refused:
            return "Hyprland didn’t take these keys. Try others."
        }
        return ""
    }

    title: "Keybinds"
    onIsLiveChanged: {
        if (isLive)
            ShortcutStore.refresh()
    }

    // Says why no key works at all, before anyone starts looking at single rows.
    SettingsGroup {
        visible: !ShortcutStore.has_hyprland || !ShortcutStore.is_island_running

        SettingRow {
            title: ShortcutStore.has_hyprland ? "Angland isn’t running" : "Keybinds need Hyprland"
            description: ShortcutStore.has_hyprland ? "Your keybinds work again as soon as it is."
                : "You can set them here. They work once Angland runs in Hyprland."

            Glyph {
                name: "warning"
                color: Theme.warning
            }
        }
    }

    SettingsGroup {
        footer: "Click a field and press the keys. Esc cancels, Backspace removes them.\n"
            + "They work while Angland runs. Your Hyprland config file stays as it is."

        Repeater {
            model: ShortcutStore.rows.length

            SettingRow {
                id: row

                required property int index
                readonly property var entry: ShortcutStore.rows[index]
                readonly property var info: page.about[entry.action]
                    ?? {title: entry.action, description: ""}

                title: info.title
                description: info.description
                warning: page.problemOf(entry)
                warningAction: entry.can_replace ? "Replace" : ""
                note: entry.is_replacing
                    ? "Replaces a keybind of yours. To get it back, change this one and run hyprctl reload." : ""
                onWarningActionTriggered: ShortcutStore.replace(entry.action)

                KeyField {
                    name: row.info.title
                    caps: row.entry.caps ?? []
                    isActive: row.entry.state === ShortcutStore.Active || row.entry.state === ShortcutStore.Waiting
                    hasProblem: row.warning.length > 0
                    onPicked: keys => ShortcutStore.set_keys(row.entry.action, keys)
                    onCleared: ShortcutStore.clear(row.entry.action)
                }
            }
        }
    }

    PushButton {
        anchors.right: parent.right
        text: "Use Suggested Keybinds"
        enabled: !ShortcutStore.is_default
        opacity: enabled ? 1 : 0.4
        onClicked: ShortcutStore.restore_defaults()
    }
}
