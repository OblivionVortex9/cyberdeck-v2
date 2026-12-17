import QtQuick
import QtQuick.Layouts

Column {
    id: root
    property string label: ""
    property string caption: ""
    property var value
    property color accent: CyberTheme.cyan
    property real fontScale: 1.0
    readonly property bool hasReading: typeof value === "number" && isFinite(value) && value >= 0 && value <= 100
    readonly property bool stacked: width < 320 * fontScale
    spacing: 4
    GridLayout {
        width: parent.width
        columns: root.stacked ? 2 : 3
        columnSpacing: 10; rowSpacing: 4
        Text {
            Layout.row: 0; Layout.column: 0
            Layout.fillWidth: root.stacked
            Layout.preferredWidth: 62 * root.fontScale
            text: root.label; textFormat: Text.PlainText
            color: CyberTheme.cyan; font.family: CyberTheme.fontFamily
            font.pixelSize: 14 * root.fontScale; font.weight: Font.Bold
        }
        SegmentedBar {
            Layout.row: root.stacked ? 1 : 0
            Layout.column: root.stacked ? 0 : 1
            Layout.columnSpan: root.stacked ? 2 : 1
            Layout.fillWidth: true
            Layout.preferredWidth: 240 * root.fontScale
            Layout.minimumWidth: 0
            Layout.alignment: Qt.AlignRight | Qt.AlignVCenter
            value: root.value; accent: root.accent; fontScale: root.fontScale
        }
        Text {
            objectName: "metricValue"
            Layout.row: 0; Layout.column: root.stacked ? 1 : 2
            Layout.preferredWidth: 66 * root.fontScale
            text: CyberTheme.percentText(root.value)
            textFormat: Text.PlainText; horizontalAlignment: Text.AlignRight
            color: root.hasReading ? root.accent : CyberTheme.muted
            font.family: CyberTheme.fontFamily; font.pixelSize: 14 * root.fontScale
            font.weight: Font.Bold
        }
    }
    Text {
        width: parent.width
        visible: text.length > 0
        text: root.caption; textFormat: Text.PlainText
        color: CyberTheme.muted; font.family: CyberTheme.fontFamily
        font.pixelSize: 12 * root.fontScale
        elide: Text.ElideRight; maximumLineCount: 1
    }
}
