import QtQuick
import AnglandSettings

SettingsPage {
    id: page

    // `tint` is only part of a style where the style is about the color.
    readonly property var styles: [
        {label: "Black", value: "black", transparency: 0, blur: false, tint: "#000000", about: "Solid black"}
    ].concat(hasGlass ? [
        {label: "Regular", value: "regular", transparency: 88, blur: true, liquid: 50, frost: 50, about: "Liquid Glass, easy to read"},
        {label: "Clear", value: "clear", transparency: 92, blur: true, liquid: 75, frost: 10, about: "Liquid Glass, almost water"}
    ] : [
        {label: "Regular", value: "regular", transparency: 45, blur: true, about: "Blur and a strong tint"},
        {label: "Clear", value: "clear", transparency: 65, blur: true, about: "Blur and a light tint"}
    ])
    readonly property bool hasGlass: ConfigStore.glass_state === ConfigStore.Ready
    readonly property var style: styles.find(style => style.transparency === ConfigStore.transparency
        && style.blur === ConfigStore.blur && (style.tint ?? ConfigStore.tint) === ConfigStore.tint
        && (style.liquid ?? ConfigStore.liquid) === ConfigStore.liquid && (style.frost ?? ConfigStore.frost) === ConfigStore.frost)

    // Contrast of white text on the tint alone, as WCAG defines it.
    readonly property real tintContrast: {
        const channel = value => value <= 0.04045 ? value / 12.92 : Math.pow((value + 0.055) / 1.055, 2.4)
        const tint = Qt.color(ConfigStore.tint)
        return 1.05 / (0.2126 * channel(tint.r) + 0.7152 * channel(tint.g) + 0.0722 * channel(tint.b) + 0.05)
    }

    title: "Appearance"

    SettingsGroup {
        SettingRow {
            title: "This window"
            description: "The pill has its own style below"

            // Room for the ring around a picture.
            Item {
                width: thumbnails.width + 6
                height: thumbnails.height + 14

                WindowThumbnails {
                    id: thumbnails
                    x: 3
                    y: 8
                    current: ConfigStore.settings_appearance
                    onPicked: value => ConfigStore.settings_appearance = value
                }
            }
        }
    }

    IslandPreview {}

    SettingsGroup {
        SettingRow {
            title: "Pill style"
            description: page.style?.about ?? "Custom"

            Segmented {
                name: "Pill style"
                options: page.styles
                current: page.style?.value
                onPicked: value => {
                    const style = page.styles.find(style => style.value === value)
                    ConfigStore.set_look(style.tint ?? ConfigStore.tint, style.transparency, style.blur,
                        style.liquid ?? ConfigStore.liquid, style.frost ?? ConfigStore.frost)
                }
            }
        }
    }

    SettingsGroup {
        SettingRow {
            title: "Tint"

            TintSwatches {
                current: ConfigStore.tint
                onPicked: color => ConfigStore.tint = color
            }
        }

        SettingRow {
            title: "Custom tint"
            warning: page.tintContrast < 4.5 ? "The island's white text is hard to read on this color" : ""

            HexField {
                value: ConfigStore.tint
                onPicked: color => ConfigStore.tint = color
            }
        }

        SettingRow {
            title: "Transparency"
            // White text needs a 54 % tint to stay readable over white.
            // The glass dims what is bright by itself, unless there is hardly any frost.
            warning: ConfigStore.transparency > 46 && !(page.hasGlass && ConfigStore.frost >= 10) ? "Text may be hard to read on bright windows" : ""

            PercentSlider {
                name: "Transparency"
                value: ConfigStore.transparency
                onMoved: value => ConfigStore.transparency = value
            }
        }

        SettingRow {
            visible: page.hasGlass
            title: "Liquid"
            description: ConfigStore.transparency > 0 ? "How much the edge bends what is behind it" : "Needs some transparency"

            PercentSlider {
                name: "Liquid"
                enabled: ConfigStore.transparency > 0
                settles: true
                value: ConfigStore.liquid
                onMoved: value => ConfigStore.liquid = value
            }
        }

        SettingRow {
            visible: page.hasGlass
            title: "Frost"
            description: "Softer and easier to read"

            PercentSlider {
                name: "Frost"
                enabled: ConfigStore.transparency > 0
                settles: true
                value: ConfigStore.frost
                onMoved: value => ConfigStore.frost = value
            }
        }

        SettingRow {
            visible: !page.hasGlass
            title: "Blur"
            description: ConfigStore.transparency > 0 ? "Hyprland sets how strong it is" : "Needs some transparency"

            ToggleSwitch {
                enabled: ConfigStore.transparency > 0
                checked: ConfigStore.blur
                Accessible.name: "Blur"
                onToggled: ConfigStore.blur = checked
            }
        }
    }

    SettingsGroup {
        visible: !page.hasGlass

        SettingRow {
            title: "Liquid Glass"
            description: ConfigStore.glass_state === ConfigStore.NoLine
                ? "Add one line at the end of ~/.config/hypr/hyprland.lua" : "Needs Hyprland with the hyprglass plugin"

            PushButton {
                visible: ConfigStore.glass_state === ConfigStore.NoLine
                text: copied.running ? "Copied" : "Copy Line"
                onClicked: {
                    ConfigStore.copy(ConfigStore.glass_line)
                    copied.restart()
                }

                Timer {
                    id: copied
                    interval: 1500
                }
            }
        }
    }

    SettingsGroup {
        SettingRow {
            title: "Wallpaper folder"
            description: "What the wallpaper page of the pill shows"

            Row {
                spacing: 8

                PushButton {
                    visible: ConfigStore.wallpaper_folder !== ""
                    text: "Default"
                    onClicked: ConfigStore.wallpaper_folder = ""
                }

                LineField {
                    value: ConfigStore.wallpaper_folder
                    placeholderText: "~/Wallpaper"
                    Accessible.name: "Wallpaper folder"
                    onEdited: text => ConfigStore.wallpaper_folder = text
                }
            }
        }
    }

    // The line may have been added in an editor meanwhile.
    Connections {
        target: Qt.application
        function onStateChanged() {
            if (Qt.application.state === Qt.ApplicationActive)
                ConfigStore.check_glass()
        }
    }
}
