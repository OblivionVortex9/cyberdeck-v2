import QtQuick

Column {
    id: root
    property string label: ""
    property var value
    property color accent: CyberTheme.usageGreen
    property real fontScale: 1.0
    readonly property bool available: typeof value === "number" && isFinite(value) && value >= 0 && value <= 100
    spacing: 9
    MetricRow {
        width: parent.width
        label: root.label
        valueText: CyberTheme.percentText(root.value)
        valueTone: root.available ? root.accent : CyberTheme.muted
        fontScale: root.fontScale
    }
    SegmentedBar {
        width: Math.min(parent.width, 260 * root.fontScale)
        x: parent.width - width
        value: root.value; accent: root.accent; fontScale: root.fontScale
    }
}
