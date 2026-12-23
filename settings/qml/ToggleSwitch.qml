import QtQuick
import QtQuick.Controls.Basic

Switch {
    id: control

    implicitWidth: 38
    implicitHeight: 22
    padding: 0
    opacity: enabled ? 1 : 0.4

    indicator: Rectangle {
        width: control.width
        height: control.height
        radius: height / 2
        color: control.checked
            ? (control.down ? Theme.accentPressed : Theme.accent)
            : (control.hovered ? Qt.alpha(Theme.track, Theme.track.a + 0.06) : Theme.track)
        border.width: control.checked ? 0 : 1
        border.color: Theme.outline

        Behavior on color {
            ColorAnimation {
                duration: Theme.durationFast
            }
        }

        Rectangle {
            readonly property real inset: 2

            // The knob stretches a little while pressed, towards the side it will move to.
            width: height + (control.down ? 3 : 0)
            height: parent.height - 2 * inset
            radius: height / 2
            anchors.verticalCenter: parent.verticalCenter
            x: control.visualPosition > 0.5 ? parent.width - width - inset : inset
            color: Theme.knob
            border.width: 1
            border.color: "#1F000000"

            Behavior on x {
                NumberAnimation {
                    duration: Theme.durationNormal
                    easing.type: Easing.OutCubic
                }
            }
            Behavior on width {
                NumberAnimation {
                    duration: Theme.durationFast
                }
            }
        }

        FocusRing {
            shown: control.visualFocus
            parentRadius: parent.radius
        }
    }

    contentItem: null
}
