import QtQuick

// Keyboard focus outline, drawn just outside its parent.
Rectangle {
    property bool shown
    property real parentRadius: Theme.radiusControl

    anchors.fill: parent
    anchors.margins: -3
    radius: parentRadius + 3
    color: "transparent"
    border.width: 3
    border.color: Theme.focus
    visible: opacity > 0
    opacity: shown ? 1 : 0

    Behavior on opacity {
        NumberAnimation {
            duration: Theme.durationFast
        }
    }
}
