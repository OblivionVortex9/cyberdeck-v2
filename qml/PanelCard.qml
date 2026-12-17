import QtQuick
import QtQuick.Layouts

Rectangle {
    id: root
    default property alias contentData: contentColumn.data
    property string title: ""
    property string subtitle: ""
    property color accent: CyberTheme.cyan
    property real fontScale: 1.0
    property string moduleIndex: ""
    property bool flat: false
    implicitWidth: 320
    implicitHeight: layout.implicitHeight + 36
    color: "transparent"
    Accessible.role: Accessible.Grouping
    Accessible.name: title
    data: [
        HologramSurface {
            anchors.fill: parent
            accent: root.accent
            baseOpacity: root.flat ? 0.48 : 0.92
            fontScale: root.fontScale
        },
        Canvas {
            id: frame
            anchors.fill: parent
            property color frameColor: root.accent
            onWidthChanged: requestPaint()
            onHeightChanged: requestPaint()
            onFrameColorChanged: requestPaint()
            onPaint: {
                var ctx = getContext("2d");
                ctx.reset();
                var cut = 12;
                ctx.beginPath();
                ctx.moveTo(0.5, 0.5);
                ctx.lineTo(width - cut, 0.5);
                ctx.lineTo(width - 0.5, cut);
                ctx.lineTo(width - 0.5, height - 0.5);
                ctx.lineTo(cut, height - 0.5);
                ctx.lineTo(0.5, height - cut);
                ctx.closePath();
                // Layered rails give a soft edge without a per-pixel blur.
                ctx.strokeStyle = Qt.rgba(frameColor.r, frameColor.g, frameColor.b, 0.045);
                ctx.lineWidth = 7;
                ctx.stroke();
                ctx.strokeStyle = Qt.rgba(frameColor.r, frameColor.g, frameColor.b, 0.1);
                ctx.lineWidth = 3;
                ctx.stroke();
                ctx.strokeStyle = Qt.rgba(frameColor.r, frameColor.g, frameColor.b, 0.38);
                ctx.lineWidth = 1;
                ctx.stroke();
                ctx.strokeStyle = frameColor;
                ctx.beginPath();
                ctx.moveTo(0.5, 28);
                ctx.lineTo(0.5, 0.5);
                ctx.lineTo(Math.min(60, width / 4), 0.5);
                ctx.moveTo(width - 36, height - 0.5);
                ctx.lineTo(width - 0.5, height - 0.5);
                ctx.lineTo(width - 0.5, height - 18);
                ctx.stroke();
                ctx.strokeStyle = CyberTheme.magenta;
                ctx.beginPath();
                ctx.moveTo(width - 34, 7);
                ctx.lineTo(width - 30, 3);
                ctx.moveTo(width - 25, 7);
                ctx.lineTo(width - 21, 3);
                ctx.stroke();
            }
        },
        Rectangle {
            x: 1; y: 1
            width: Math.max(0, root.width - 14)
            height: 42
            gradient: Gradient {
                GradientStop { position: 0; color: Qt.rgba(root.accent.r, root.accent.g, root.accent.b, 0.075) }
                GradientStop { position: 1; color: "transparent" }
            }
        },
        Column {
            id: layout
            z: 1
            x: 18; y: 18
            width: root.width - 36
            spacing: 16
            Column {
                width: parent.width
                spacing: 8
                RowLayout {
                    width: parent.width
                    spacing: 10
                    Text {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        text: root.title
                        textFormat: Text.PlainText
                        color: root.accent
                        style: Text.Outline
                        styleColor: Qt.rgba(root.accent.r, root.accent.g, root.accent.b, 0.15)
                        font.family: CyberTheme.fontFamily
                        font.pixelSize: (root.flat ? 16 : 14) * root.fontScale
                        font.weight: Font.DemiBold
                        font.letterSpacing: 0.6
                        wrapMode: Text.Wrap
                    }
                    Text {
                        visible: root.moduleIndex.length > 0
                        text: root.moduleIndex
                        textFormat: Text.PlainText
                        color: CyberTheme.muted
                        font.family: CyberTheme.fontFamily
                        font.pixelSize: 10 * root.fontScale
                    }
                }
                Text {
                    width: parent.width
                    text: root.subtitle
                    textFormat: Text.PlainText
                    color: CyberTheme.muted
                    font.family: CyberTheme.fontFamily
                    font.pixelSize: 11 * root.fontScale
                    wrapMode: Text.Wrap
                    visible: text.length > 0
                }
                Rectangle {
                    width: parent.width
                    height: 1
                    color: CyberTheme.line
                    Rectangle { width: Math.min(42, parent.width); height: 1; color: root.accent }
                }
            }
            Column { id: contentColumn; width: parent.width; spacing: 16 }
        }
    ]
}
