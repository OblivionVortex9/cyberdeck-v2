import QtQuick

Column {
    id: root
    required property var gpuModel
    property real fontScale: 1.0
    spacing: 12
    Text {
        width: parent.width
        text: qsTr("GRAPHICS // ADAPTERS")
        textFormat: Text.PlainText
        color: CyberTheme.green
        font.family: CyberTheme.fontFamily
        font.pixelSize: 10 * root.fontScale
        font.weight: Font.DemiBold
        font.letterSpacing: 1.5
        wrapMode: Text.Wrap
    }
    Text {
        objectName: "gpuSummary"
        width: parent.width
        text: root.gpuModel.summary
        textFormat: Text.PlainText
        color: root.gpuModel.stale ? "#ffd18c" : CyberTheme.muted
        font.family: CyberTheme.fontFamily
        font.pixelSize: 12 * root.fontScale
        wrapMode: Text.Wrap
    }
    Repeater {
        model: root.gpuModel
        delegate: Column {
            id: gpuRow
            required property string itemKey
            required property string displayName
            required property var percentage
            required property bool available
            required property string detail
            objectName: "gpu_" + itemKey
            width: parent.width
            spacing: 8
            UsageMeter {
                width: parent.width
                label: gpuRow.displayName
                value: gpuRow.available ? gpuRow.percentage : undefined
                fontScale: root.fontScale
            }
            Text {
                width: parent.width
                text: gpuRow.detail
                textFormat: Text.PlainText
                color: CyberTheme.muted
                font.family: CyberTheme.fontFamily
                font.pixelSize: 11 * root.fontScale
                wrapMode: Text.Wrap
            }
        }
    }
    Text {
        objectName: "gpuLastUpdated"
        width: parent.width
        text: root.gpuModel.lastUpdatedText
        textFormat: Text.PlainText
        color: CyberTheme.muted
        font.family: CyberTheme.fontFamily
        font.pixelSize: 11 * root.fontScale
        wrapMode: Text.Wrap
    }
}
