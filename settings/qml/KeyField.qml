import QtQuick
import QtQuick.Controls.Basic
import AnglandSettings

// Shows the keys of one shortcut and records new ones: click, press the keys, done.
Control {
    id: field

    property var caps: []
    property string name
    // Drawn quieter while the keys do not work.
    property bool isActive: true
    property bool hasProblem: false
    property bool isRecording: false
    // Held modifiers, as Qt flags.
    property int held: 0
    property bool needsModifier: false
    signal picked(string keys)
    signal cleared

    readonly property int commandMask: Qt.MetaModifier | Qt.ControlModifier | Qt.AltModifier
    readonly property var modifiers: [
        {flag: Qt.MetaModifier, cap: "Super", keys: "SUPER", codes: [Qt.Key_Meta, Qt.Key_Super_L, Qt.Key_Super_R]},
        {flag: Qt.ControlModifier, cap: "Ctrl", keys: "CTRL", codes: [Qt.Key_Control]},
        {flag: Qt.AltModifier, cap: "Alt", keys: "ALT", codes: [Qt.Key_Alt]},
        {flag: Qt.ShiftModifier, cap: "Shift", keys: "SHIFT", codes: [Qt.Key_Shift]}
    ]
    readonly property var heldCaps: modifiers.filter(m => held & m.flag).map(m => m.cap)

    function start() {
        if (isRecording)
            return
        held = 0
        needsModifier = false
        isRecording = true
        ShortcutStore.capture(true)
    }

    function stop() {
        if (!isRecording)
            return
        isRecording = false
        needsModifier = false
        ShortcutStore.capture(false)
    }

    // Returns the flag of a modifier key, 0 for any other key.
    function flagOf(key) {
        return modifiers.find(m => m.codes.indexOf(key) !== -1)?.flag ?? 0
    }

    function record(event) {
        const flag = flagOf(event.key)
        if (flag) {
            held |= flag
            needsModifier = false
            return
        }
        const mods = held | (event.modifiers & (commandMask | Qt.ShiftModifier))
        if (mods === 0 && event.key === Qt.Key_Escape) {
            stop()
            return
        }
        if (mods === 0 && (event.key === Qt.Key_Backspace || event.key === Qt.Key_Delete)) {
            stop()
            cleared()
            return
        }
        const key = ShortcutStore.get_key_name(event.nativeScanCode, event.key)
        if (key === "")
            return
        if (!(mods & commandMask)) {
            needsModifier = true
            return
        }
        stop()
        picked(modifiers.filter(m => mods & m.flag).map(m => m.keys).concat(key).join(" + "))
    }

    implicitWidth: 192
    implicitHeight: 28
    padding: 0
    opacity: enabled ? 1 : 0.4
    focusPolicy: Qt.StrongFocus
    hoverEnabled: true
    Accessible.role: Accessible.Button
    Accessible.name: name + ": " + (isRecording ? "recording" : (caps.length > 0 ? caps.join(" ") : "no keys"))
    Accessible.onPressAction: start()

    onActiveFocusChanged: {
        if (!activeFocus)
            stop()
    }
    onVisibleChanged: {
        if (!visible)
            stop()
    }
    Component.onDestruction: stop()

    Connections {
        target: field.Window.window
        function onActiveChanged() {
            if (!field.Window.active)
                field.stop()
        }
    }

    // The window's own shortcuts, such as Ctrl+W, wait while keys are recorded.
    Keys.onShortcutOverride: event => event.accepted = isRecording
    Keys.onPressed: event => {
        if (isRecording) {
            if (event.key === Qt.Key_Tab && !held) {
                stop()
                return
            }
            event.accepted = true
            if (!event.isAutoRepeat)
                record(event)
        } else if (event.key === Qt.Key_Space || event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
            event.accepted = true
            if (!event.isAutoRepeat)
                start()
        } else if (event.key === Qt.Key_Backspace || event.key === Qt.Key_Delete) {
            event.accepted = true
            cleared()
        }
    }
    Keys.onReleased: event => {
        if (!isRecording || event.isAutoRepeat)
            return
        event.accepted = true
        held &= ~flagOf(event.key)
    }

    // The keys end where the other controls of a card end; the frame around them reaches a little further.
    rightInset: -4

    background: Rectangle {
        radius: Theme.radiusControl
        color: field.isRecording ? Theme.field : (mouse.containsMouse ? Theme.fill : "transparent")
        border.width: 1
        border.color: field.isRecording ? Theme.accent
            : (mouse.containsMouse ? Theme.fieldOutline : "transparent")

        FocusRing {
            shown: field.isRecording || field.visualFocus
        }
    }

    contentItem: Item {
        MouseArea {
            id: mouse
            anchors.fill: parent
            hoverEnabled: true
            onPressed: {
                if (field.isRecording) {
                    field.stop()
                } else {
                    field.forceActiveFocus(Qt.MouseFocusReason)
                    field.start()
                }
            }
        }

        TextLabel {
            anchors.right: parent.right
            anchors.rightMargin: field.isRecording ? (parent.width - width) / 2 : 0
            anchors.verticalCenter: parent.verticalCenter
            visible: field.isRecording ? field.heldCaps.length === 0 : field.caps.length === 0
            text: field.isRecording ? (field.needsModifier ? "Add Super, Ctrl or Alt" : "Press the keys") : "Add Keys"
            color: field.needsModifier ? Theme.text : Theme.secondary
        }

        Row {
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            spacing: 4

            Repeater {
                model: field.isRecording ? field.heldCaps : field.caps

                KeyCap {
                    required property string modelData
                    text: modelData
                    isQuiet: !field.isRecording && !field.isActive
                    hasProblem: !field.isRecording && field.hasProblem
                }
            }
        }
    }

    component KeyCap: Rectangle {
        id: cap

        property alias text: label.text
        property bool isQuiet: false
        property bool hasProblem: false

        width: Math.max(20, label.implicitWidth + 12)
        height: 20
        radius: 5
        color: Theme.keycap
        border.width: 1
        border.color: hasProblem ? Theme.warning : Theme.keycapEdge
        opacity: isQuiet ? 0.6 : 1

        TextLabel {
            id: label
            anchors.centerIn: parent
            font.pixelSize: 12
            font.weight: Font.Medium
        }
    }
}
