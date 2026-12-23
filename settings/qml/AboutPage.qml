import QtQuick
import AnglandSettings

SettingsPage {
    title: "About"

    Column {
        width: parent.width
        spacing: 4

        Image {
            anchors.horizontalCenter: parent.horizontalCenter
            width: 112
            height: 112
            source: "angland-settings.png"
            sourceSize: Qt.size(448, 448)
            mipmap: true
        }

        TextLabel {
            anchors.horizontalCenter: parent.horizontalCenter
            text: "Angland"
            font.pixelSize: Theme.textTitle
            font.weight: Font.DemiBold
        }

        TextLabel {
            anchors.horizontalCenter: parent.horizontalCenter
            text: "By Ang"
        }

        TextLabel {
            anchors.horizontalCenter: parent.horizontalCenter
            text: "Version " + ConfigStore.version
            color: Theme.secondary
        }
    }

    SettingsGroup {
        SettingRow {
            title: "Based on Tide Island by enhaoswen"
            description: "GPL-3.0"

            PushButton {
                text: "View Source"
                Accessible.name: "View Tide Island on GitHub"
                onClicked: Qt.openUrlExternally("https://github.com/enhaoswen/Tide-Island-New")
            }
        }
    }
}
