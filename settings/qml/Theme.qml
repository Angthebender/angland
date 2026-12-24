pragma Singleton
import QtQuick
import AnglandSettings

// Design tokens of the settings window. Sizes sit on a 4 px grid.
QtObject {
    readonly property bool isDark: ConfigStore.settings_appearance === "dark"
        || (ConfigStore.settings_appearance !== "light" && isDesktopDark)
    // Without a stated preference the palette tells which one the desktop uses.
    readonly property bool isDesktopDark: Qt.styleHints.colorScheme === Qt.ColorScheme.Dark
        || (Qt.styleHints.colorScheme === Qt.ColorScheme.Unknown && systemPalette.window.hslLightness < 0.5)
    readonly property SystemPalette systemPalette: SystemPalette {}

    readonly property color accent: "#0A84FF"
    readonly property color accentPressed: "#0070E0"
    readonly property color accentText: "#FFFFFF"
    readonly property color focus: "#990A84FF"
    readonly property color warning: "#FF9F0A"
    readonly property color error: isDark ? "#FF453A" : "#D70015"

    readonly property color window: isDark ? "#000000" : "#F3F3F5"
    readonly property color sidebar: isDark ? "#111113" : "#E8E8EB"
    readonly property color card: isDark ? "#1C1C1E" : "#FFFFFF"
    readonly property color outline: isDark ? "#14FFFFFF" : "#14000000"
    readonly property color separator: isDark ? "#17FFFFFF" : "#17000000"
    readonly property color text: isDark ? "#F5F5F7" : "#1D1D1F"
    readonly property color secondary: isDark ? "#A6A6AB" : "#66666B"
    // Translucent layers for the parts of a control, from faint to strong.
    readonly property color fill: isDark ? "#1AFFFFFF" : "#12000000"
    readonly property color fillHover: isDark ? "#26FFFFFF" : "#1C000000"
    readonly property color fillPressed: isDark ? "#33FFFFFF" : "#2B000000"
    // A switch that is off, and the empty part of a slider.
    readonly property color track: isDark ? "#33FFFFFF" : "#26000000"
    readonly property color field: isDark ? "#14FFFFFF" : "#FFFFFF"
    readonly property color fieldOutline: isDark ? "#29FFFFFF" : "#33000000"
    readonly property color keycap: isDark ? "#3A3A3C" : "#FFFFFF"
    readonly property color keycapEdge: isDark ? "#1FFFFFFF" : "#2E000000"
    // The raised part of a segmented control, and knobs.
    readonly property color raised: isDark ? "#6B6B70" : "#FFFFFF"
    readonly property color knob: "#FFFFFF"

    readonly property string family: {
        const installed = Qt.fontFamilies()
        const found = ["Inter", "Inter Variable"].find(name => installed.indexOf(name) !== -1)
        return found ?? "sans-serif"
    }
    readonly property int textSmall: 11
    readonly property int textBody: 13
    readonly property int textBrand: 15
    readonly property int textTitle: 20

    readonly property int radiusControl: 6
    readonly property int radiusCard: 10
    readonly property int controlHeight: 24

    readonly property int durationFast: 120
    readonly property int durationNormal: 200
}
