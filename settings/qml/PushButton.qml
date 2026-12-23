import QtQuick
import QtQuick.Controls.Basic

Button {
    id: control

    property bool isPrimary     // what Return does next to a field
    property bool isDestructive // takes something away

    implicitWidth: contentItem.implicitWidth + 24
    implicitHeight: Theme.controlHeight
    padding: 0
    Keys.onReturnPressed: click()
    Keys.onEnterPressed: click()

    background: Rectangle {
        radius: Theme.radiusControl
        color: control.isPrimary ? (control.down ? Theme.accentPressed : Theme.accent)
            : (control.down ? Theme.fillPressed : (control.hovered ? Theme.fillHover : Theme.fill))

        FocusRing {
            shown: control.visualFocus
        }
    }

    contentItem: TextLabel {
        text: control.text
        color: control.isPrimary ? Theme.accentText : (control.isDestructive ? Theme.error : Theme.text)
        font.weight: Font.Medium
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
    }
}
