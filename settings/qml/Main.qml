import QtQuick
import QtQuick.Layouts
import AnglandSettings

Window {
    id: root

    // Name of the page to open on, from the command line.
    property string startPage

    width: 760
    height: 560
    minimumWidth: 640
    minimumHeight: 440
    visible: true
    title: "Angland Settings"
    color: Theme.window

    // Ends editing, so a number that was typed but not confirmed is saved too.
    onClosing: sidebar.forceActiveFocus()

    Shortcut {
        sequences: [StandardKey.Close, StandardKey.Quit]
        onActivated: root.close()
    }

    Sidebar {
        id: sidebar

        width: 192
        height: parent.height
        focus: true
        currentIndex: Math.max(0, pages.findIndex(page => page.title.toLowerCase() === root.startPage.toLowerCase()))
        pages: [
            {title: "Appearance", glyph: "appearance"},
            {title: "Position", glyph: "position"},
            {title: "Clock", glyph: "clock"},
            {title: "Glance", glyph: "custom"},
            {title: "Weather", glyph: "weather"},
            {title: "Calendars", glyph: "calendar"},
            {title: "Notifications", glyph: "bell"},
            {title: "Devices", glyph: "devices"},
            {title: "Plugins", glyph: "plugins"},
            {title: "Keybinds", glyph: "keyboard"},
            {title: "Advanced", glyph: "advanced"},
            {title: "About", glyph: "about"}
        ]
        onPicked: index => {
            currentIndex = index
            fade.restart()
        }
    }

    StatusBanner {
        id: banner

        anchors.left: sidebar.right
        anchors.right: parent.right
        height: implicitHeight
    }

    StackLayout {
        id: stack

        // A file that cannot be read must not be replaced by what is shown here.
        readonly property bool isEditable: ConfigStore.file_state !== ConfigStore.Unreadable

        anchors.left: sidebar.right
        anchors.right: parent.right
        anchors.top: banner.bottom
        anchors.bottom: parent.bottom
        currentIndex: sidebar.currentIndex

        AppearancePage {
            enabled: stack.isEditable
        }
        PositionPage {
            enabled: stack.isEditable
        }
        ClockPage {
            enabled: stack.isEditable
        }
        CustomPage {
            enabled: stack.isEditable
        }
        WeatherPage {
            enabled: stack.isEditable
        }
        CalendarsPage {}
        NotificationsPage {
            enabled: stack.isEditable
        }
        DevicesPage {
            enabled: stack.isEditable
        }
        PluginsPage {
            enabled: stack.isEditable
        }
        KeybindsPage {
            enabled: stack.isEditable
        }
        AdvancedPage {
            isEditable: stack.isEditable
        }
        AboutPage {}
    }

    NumberAnimation {
        id: fade

        target: stack
        property: "opacity"
        from: 0
        to: 1
        duration: Theme.durationNormal
        easing.type: Easing.OutCubic
    }
}
