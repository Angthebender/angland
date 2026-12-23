import QtQuick
import QtQuick.Layouts
import AnglandSettings

// Says that the config file could not be read or written, and stays until that is solved.
Item {
    id: banner

    readonly property int fileState: ConfigStore.file_state
    readonly property bool isShown: fileState !== ConfigStore.Ok
    readonly property bool isUnreadable: fileState === ConfigStore.Unreadable

    implicitHeight: isShown ? card.height + 16 : 0
    visible: height > 0
    clip: true

    Behavior on implicitHeight {
        NumberAnimation {
            duration: Theme.durationNormal
            easing.type: Easing.OutCubic
        }
    }

    Rectangle {
        id: card

        x: 24
        y: 16
        width: parent.width - 48
        height: layout.implicitHeight + 20
        radius: Theme.radiusCard
        color: Qt.alpha(Theme.error, Theme.isDark ? 0.2 : 0.1)
        border.width: 1
        border.color: Qt.alpha(Theme.error, 0.35)
        Accessible.role: Accessible.AlertMessage
        Accessible.name: title.text + ". " + detail.text

        RowLayout {
            id: layout

            x: 12
            y: 10
            width: parent.width - 24
            spacing: 12

            Glyph {
                name: "warning"
                color: Theme.error
            }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2

                TextLabel {
                    id: title
                    Layout.fillWidth: true
                    text: banner.isUnreadable ? "The settings file can't be read" : "Your last change isn't saved"
                    font.weight: Font.DemiBold
                    wrapMode: Text.WordWrap
                }

                TextLabel {
                    id: detail
                    Layout.fillWidth: true
                    text: banner.isUnreadable
                        ? "It has a mistake in it, so nothing can be changed here. Fix the file, or delete it and Angland writes a new one."
                        : "Angland can't write its settings file. Check that the file isn't locked and the disk isn't full."
                    color: Theme.secondary
                    font.pixelSize: Theme.textSmall
                    lineHeight: 1.15
                    wrapMode: Text.WordWrap
                }
            }

            PushButton {
                visible: banner.isUnreadable
                text: "Open File"
                onClicked: ConfigStore.open_file()
            }

            PushButton {
                text: "Try Again"
                onClicked: ConfigStore.retry()
            }
        }
    }
}
