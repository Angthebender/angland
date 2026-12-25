import QtQuick
import QtQuick.Shapes

// Line icon drawn on a 20 x 20 grid.
Item {
    id: glyph

    property string name
    property color color: Theme.text

    readonly property var paths: ({
        appearance: {stroke: "M10 2.5a7.5 7.5 0 1 0 0 15a7.5 7.5 0 1 0 0 -15Z", fill: "M10 2.5a7.5 7.5 0 0 1 0 15Z"},
        position: {
            stroke: "M5 3.5h10a2.5 2.5 0 0 1 2.5 2.5v8a2.5 2.5 0 0 1 -2.5 2.5h-10a2.5 2.5 0 0 1 -2.5 -2.5v-8a2.5 2.5 0 0 1 2.5 -2.5Z",
            fill: "M8 6h4a1.5 1.5 0 0 1 0 3h-4a1.5 1.5 0 0 1 0 -3Z"
        },
        clock: {stroke: "M10 2.5a7.5 7.5 0 1 0 0 15a7.5 7.5 0 1 0 0 -15ZM10 6v4.25l2.75 1.75", fill: ""},
        custom: {
            stroke: "M4.25 3h2.5a1.25 1.25 0 0 1 1.25 1.25v2.5a1.25 1.25 0 0 1 -1.25 1.25h-2.5a1.25 1.25 0 0 1 -1.25 -1.25v-2.5a1.25 1.25 0 0 1 1.25 -1.25Z"
                + "M13.25 3h2.5a1.25 1.25 0 0 1 1.25 1.25v2.5a1.25 1.25 0 0 1 -1.25 1.25h-2.5a1.25 1.25 0 0 1 -1.25 -1.25v-2.5a1.25 1.25 0 0 1 1.25 -1.25Z"
                + "M4.25 12h2.5a1.25 1.25 0 0 1 1.25 1.25v2.5a1.25 1.25 0 0 1 -1.25 1.25h-2.5a1.25 1.25 0 0 1 -1.25 -1.25v-2.5a1.25 1.25 0 0 1 1.25 -1.25Z"
                + "M14.5 12v5M12 14.5h5",
            fill: ""
        },
        weather: {
            stroke: "M6 16h7.5a3 3 0 0 0 .5-5.96a4 4 0 0 0-7.8-.7a3.34 3.34 0 0 0 -.2 6.66ZM13.5 6.8a2.9 2.9 0 0 1 3.4 4.1"
                + "M15.2 2.5v1.2M19 6.6h-1.2M11.6 3.6l.8.8M18.4 3.6l-.8.8",
            fill: ""
        },
        calendar: {
            stroke: "M5 4h10a2.5 2.5 0 0 1 2.5 2.5v8a2.5 2.5 0 0 1 -2.5 2.5h-10a2.5 2.5 0 0 1 -2.5 -2.5v-8a2.5 2.5 0 0 1 2.5 -2.5Z"
                + "M2.5 8h15M6.5 2.25v2.5M13.5 2.25v2.5",
            fill: "M13 11.4a1.35 1.35 0 1 0 0 2.7a1.35 1.35 0 1 0 0 -2.7Z"
        },
        keyboard: {
            stroke: "M4.5 5h11a2 2 0 0 1 2 2v6a2 2 0 0 1 -2 2h-11a2 2 0 0 1 -2 -2v-6a2 2 0 0 1 2 -2ZM7 12h6"
                + "M5.75 8.5h.01M8.6 8.5h.01M11.4 8.5h.01M14.25 8.5h.01",
            fill: ""
        },
        bell: {
            stroke: "M10 2.75a4.75 4.75 0 0 1 4.75 4.75c0 3.2 .9 4.6 1.9 5.75h-13.3c1 -1.15 1.9 -2.55 1.9 -5.75a4.75 4.75 0 0 1 4.75 -4.75ZM8.25 16a1.9 1.9 0 0 0 3.5 0",
            fill: ""
        },
        plugins: {
            stroke: "M7.5 2.75v3.75M12.5 2.75v3.75M4 6.75h12v2.75a6 6 0 0 1 -12 0ZM10 15.5v2.25",
            fill: ""
        },
        devices: {
            stroke: "M3.5 12.5v-2.5a6.5 6.5 0 0 1 13 0v2.5M5 11.5h.5a1.25 1.25 0 0 1 1.25 1.25v2.5a1.25 1.25 0 0 1 -1.25 1.25h-.5a1.5 1.5 0 0 1 -1.5 -1.5v-2a1.5 1.5 0 0 1 1.5 -1.5Z"
                + "M15 11.5h-.5a1.25 1.25 0 0 0 -1.25 1.25v2.5a1.25 1.25 0 0 0 1.25 1.25h.5a1.5 1.5 0 0 0 1.5 -1.5v-2a1.5 1.5 0 0 0 -1.5 -1.5Z",
            fill: ""
        },
        advanced: {
            stroke: "M2.5 6h7.25M14.25 6h3.25M12 3.75a2.25 2.25 0 1 0 0 4.5a2.25 2.25 0 1 0 0 -4.5Z"
                + "M2.5 14h3.25M10.25 14h7.25M8 11.75a2.25 2.25 0 1 0 0 4.5a2.25 2.25 0 1 0 0 -4.5Z",
            fill: ""
        },
        about: {
            stroke: "M10 2.5a7.5 7.5 0 1 0 0 15a7.5 7.5 0 1 0 0 -15ZM10 9.25v4.5",
            fill: "M10 5.4a1.05 1.05 0 1 0 0 2.1a1.05 1.05 0 1 0 0 -2.1Z"
        },
        warning: {
            stroke: "M10 3.25l7.25 12.75h-14.5ZM10 8v3.5",
            fill: "M10 13a.9 .9 0 1 0 0 1.8a.9 .9 0 1 0 0 -1.8Z"
        },
        up: {stroke: "M5.5 12.25l4.5 -4.5l4.5 4.5", fill: ""},
        down: {stroke: "M5.5 7.75l4.5 4.5l4.5 -4.5", fill: ""},
        plus: {stroke: "M10 4.5v11M4.5 10h11", fill: ""},
        check: {stroke: "M4.5 10.5l3.75 3.75l7.25 -8.5", fill: ""},
        workspaces: {stroke: "M4.5 13v2.5M10 4.5v11M15.5 9v6.5", fill: ""},
        bars: {stroke: "M4.5 8.5v3M10 4.5v11M15.5 7v6", fill: ""}
    })
    readonly property var path: paths[name] ?? {stroke: "", fill: ""}
    property real strokeWidth: 1.6

    implicitWidth: 20
    implicitHeight: 20

    Shape {
        width: 20
        height: 20
        scale: glyph.width / 20
        transformOrigin: Item.TopLeft
        preferredRendererType: Shape.CurveRenderer

        ShapePath {
            strokeColor: glyph.color
            strokeWidth: glyph.strokeWidth
            fillColor: "transparent"
            capStyle: ShapePath.RoundCap
            joinStyle: ShapePath.RoundJoin

            PathSvg {
                path: glyph.path.stroke
            }
        }

        ShapePath {
            strokeWidth: -1
            fillColor: glyph.color

            PathSvg {
                path: glyph.path.fill
            }
        }
    }
}
