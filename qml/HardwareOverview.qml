import QtQuick
import QtQuick.Layouts

Column {
    id: root
    required property QtObject appModel
    property real fontScale: 1.0
    signal viewAllRequested(var opener)
    readonly property int hiddenReadings: Math.max(0,
        appModel.storagePreviewModel.totalCount + appModel.diskActivityModel.count
        + appModel.gpuPreviewModel.totalCount - appModel.gpuPreviewModel.count
        + appModel.sensorPreviewModel.totalCount - appModel.sensorPreviewModel.count)
    spacing: 16
    Flow {
        width: parent.width; spacing: 12
        Text { text: qsTr("TIME"); color: CyberTheme.cyan; font.family: CyberTheme.fontFamily; font.pixelSize: 12 * root.fontScale }
        Text { text: root.appModel.workspaceModel.hasSnapshot ? root.appModel.workspaceModel.localTimeText : qsTr("--:--"); textFormat: Text.PlainText; color: CyberTheme.text; font.family: CyberTheme.fontFamily; font.pixelSize: 13 * root.fontScale }
        Text { text: root.appModel.workspaceModel.hasSnapshot ? root.appModel.workspaceModel.localDateText : qsTr("Date unavailable"); textFormat: Text.PlainText; color: CyberTheme.muted; font.family: CyberTheme.fontFamily; font.pixelSize: 12 * root.fontScale }
    }
    Column {
        width: parent.width; spacing: 15
        Repeater {
            model: root.appModel.hardwareModel
            delegate: CompactUsageRow {
                required property string itemKey
                required property var percentage
                required property bool available
                objectName: "previewHardware_" + itemKey
                width: parent.width
                label: itemKey === "cpu" ? qsTr("CPU") : qsTr("RAM")
                value: available ? percentage : undefined
                accent: itemKey === "cpu" ? CyberTheme.blue : CyberTheme.usageGreen
                fontScale: root.fontScale
            }
        }
        CompactUsageRow {
            objectName: "previewDiskActivity"
            width: parent.width; label: qsTr("DSK")
            value: root.appModel.diskActivityModel.aggregateAvailable ? root.appModel.diskActivityModel.aggregatePercentage : undefined
            accent: CyberTheme.violet; fontScale: root.fontScale
        }
        Repeater {
            id: graphics
            model: root.appModel.gpuPreviewModel
            delegate: CompactUsageRow {
                required property int index
                required property string itemKey
                required property string displayName
                required property var percentage
                required property bool available
                objectName: "previewGpu_" + itemKey
                width: parent.width; label: qsTr("GPU-%1").arg(index)
                caption: displayName
                value: available ? percentage : undefined
                accent: CyberTheme.usageGreen; fontScale: root.fontScale
            }
        }
        Text {
            visible: graphics.count === 0
            text: qsTr("GPU   No adapter reported")
            textFormat: Text.PlainText; color: CyberTheme.muted
            font.family: CyberTheme.fontFamily; font.pixelSize: 13 * root.fontScale
            width: parent.width; wrapMode: Text.Wrap
        }
    }
    Rectangle { width: parent.width; height: 1; color: CyberTheme.line }
    Column {
        width: parent.width; spacing: 11
        Text { text: qsTr("TEMPERATURE & FANS"); color: CyberTheme.violet; font.family: CyberTheme.fontFamily; font.pixelSize: 13 * root.fontScale; font.weight: Font.DemiBold }
        Repeater {
            id: cooling
            model: root.appModel.sensorPreviewModel
            delegate: Column {
                id: reading
                required property string itemKey
                required property string previewName
                required property bool available
                required property string valueText
                required property string statusText
                required property string statusTone
                objectName: "previewSensor_" + itemKey
                width: parent.width
                CompactSensorRow {
                    width: parent.width
                    label: reading.previewName
                    valueText: reading.available ? reading.valueText : qsTr("N/A")
                    statusText: reading.statusText
                    statusTone: reading.statusTone
                    fontScale: root.fontScale
                }
            }
        }
        Text {
            visible: cooling.count === 0
            width: parent.width; text: qsTr("No sensor readings available")
            textFormat: Text.PlainText; color: CyberTheme.muted
            font.family: CyberTheme.fontFamily; font.pixelSize: 13 * root.fontScale; wrapMode: Text.Wrap
        }
    }
    ActionButton {
        id: viewAllButton
        objectName: "hardwareViewAllButton"
        text: root.hiddenReadings > 0 ? qsTr("VIEW ALL (+%1)").arg(root.hiddenReadings) : qsTr("VIEW ALL"); fontScale: root.fontScale
        onClicked: root.viewAllRequested(viewAllButton)
    }
}
