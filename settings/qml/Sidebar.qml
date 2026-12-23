import QtQuick
import QtQuick.Controls.Basic

// Brand and page list. One tab stop; Up and Down change the page.
Control {
    id: control

    // [{title, glyph}]
    property var pages: []
    property int currentIndex
    signal picked(int index)

    function step(by) {
        const next = Math.max(0, Math.min(pages.length - 1, currentIndex + by))
        if (next !== currentIndex)
            picked(next)
    }

    padding: 12
    topPadding: 20
    focusPolicy: Qt.StrongFocus
    Accessible.role: Accessible.List
    Accessible.name: "Pages"
    Keys.onUpPressed: step(-1)
    Keys.onDownPressed: step(1)

    background: Rectangle {
        color: Theme.sidebar

        Rectangle {
            anchors.right: parent.right
            width: 1
            height: parent.height
            color: Theme.outline
        }
    }

    contentItem: Item {
        Row {
            id: brand
            x: 4
            height: 28
            spacing: 8

            Image {
                width: 28
                height: 28
                source: "angland-settings.png"
                sourceSize: Qt.size(112, 112)
                mipmap: true
            }

            TextLabel {
                anchors.verticalCenter: parent.verticalCenter
                text: "Angland"
                font.pixelSize: Theme.textBrand
                font.weight: Font.DemiBold
            }
        }

        Column {
            anchors.top: brand.bottom
            anchors.topMargin: 20
            width: parent.width
            spacing: 2

            Repeater {
                model: control.pages

                Rectangle {
                    id: row

                    required property int index
                    required property var modelData
                    readonly property bool isCurrent: index === control.currentIndex

                    width: parent.width
                    height: 32
                    radius: 8
                    color: isCurrent ? Theme.accent
                        : (mouse.pressed ? Theme.fillHover : (mouse.containsMouse ? Theme.fill : "transparent"))
                    Accessible.role: Accessible.ListItem
                    Accessible.name: modelData.title
                    Accessible.selected: isCurrent
                    Accessible.onPressAction: control.picked(index)

                    Glyph {
                        x: 8
                        anchors.verticalCenter: parent.verticalCenter
                        width: 18
                        height: 18
                        name: row.modelData.glyph
                        color: row.isCurrent ? Theme.accentText : Theme.accent
                    }

                    TextLabel {
                        x: 36
                        width: parent.width - x - 8
                        anchors.verticalCenter: parent.verticalCenter
                        text: row.modelData.title
                        color: row.isCurrent ? Theme.accentText : Theme.text
                        font.weight: Font.Medium
                        elide: Text.ElideRight
                    }

                    FocusRing {
                        shown: row.isCurrent && control.visualFocus
                        parentRadius: row.radius
                    }

                    MouseArea {
                        id: mouse
                        anchors.fill: parent
                        hoverEnabled: true
                        onPressed: control.forceActiveFocus(Qt.MouseFocusReason)
                        onClicked: control.picked(row.index)
                    }
                }
            }
        }
    }
}
