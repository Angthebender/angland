import QtQuick
import QtQuick.Controls.Basic

Button {
    id: control

    implicitWidth: contentItem.implicitWidth + 24
    implicitHeight: Theme.controlHeight
    padding: 0
    Keys.onReturnPressed: click()
    Keys.onEnterPressed: click()

    background: Rectangle {
        radius: Theme.radiusControl
        color: control.down ? Theme.fillPressed : (control.hovered ? Theme.fillHover : Theme.fill)

        FocusRing {
            shown: control.visualFocus
        }
    }

    contentItem: TextLabel {
        text: control.text
        font.weight: Font.Medium
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
    }
}
