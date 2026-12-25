import QtQuick
import QtQuick.Effects
import AnglandSettings

// The icon of a device, in the color of the text around it.
Image {
    id: image

    property string name
    property color color: Theme.text

    width: 22
    height: 22
    source: name ? "file://" + ConfigStore.resource_dir + "/device-icons/" + name + ".png" : ""
    mipmap: true
    layer.enabled: true
    layer.effect: MultiEffect {
        colorization: 1
        colorizationColor: image.color
    }
}
