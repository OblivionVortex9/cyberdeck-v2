import QtQuick

Column {
    id: root
    required property QtObject appModel
    property real fontScale: 1.0
    spacing: 24
    Text { width: parent.width; text: qsTr("SYSTEM"); color: CyberTheme.cyan; font.family: CyberTheme.fontFamily; font.pixelSize: 15 * root.fontScale; font.weight: Font.DemiBold }
    Text { objectName: "hardwareSummary"; width: parent.width; text: root.appModel.hardwareModel.summary; textFormat: Text.PlainText; color: CyberTheme.muted; font.family: CyberTheme.fontFamily; font.pixelSize: 13 * root.fontScale; wrapMode: Text.Wrap }
    Repeater {
        model: root.appModel.hardwareModel
        delegate: Column {
            id: hardware
            required property string itemKey
            required property string displayName
            required property var percentage
            required property bool available
            required property string detail
            objectName: "usage_" + itemKey
            width: parent.width; spacing: 8
            UsageMeter { width: parent.width; label: hardware.displayName; value: hardware.available ? hardware.percentage : undefined; accent: hardware.itemKey === "cpu" ? CyberTheme.blue : CyberTheme.usageGreen; fontScale: root.fontScale }
            Text { objectName: "hardwareDetail_" + hardware.itemKey; width: parent.width; text: hardware.detail; textFormat: Text.PlainText; color: CyberTheme.muted; font.family: CyberTheme.fontFamily; font.pixelSize: 13 * root.fontScale; wrapMode: Text.Wrap }
        }
    }
    Text { objectName: "hardwareLastUpdated"; width: parent.width; text: root.appModel.hardwareModel.lastUpdatedText; textFormat: Text.PlainText; color: CyberTheme.muted; font.family: CyberTheme.fontFamily; font.pixelSize: 12 * root.fontScale; wrapMode: Text.Wrap }
    Rectangle { width: parent.width; height: 1; color: CyberTheme.line }
    Column {
        objectName: "diskActivitySection"
        width: parent.width; spacing: 16
        Text { width: parent.width; text: qsTr("DISK ACTIVITY"); color: CyberTheme.violet; font.family: CyberTheme.fontFamily; font.pixelSize: 15 * root.fontScale; font.weight: Font.DemiBold }
        Text { objectName: "diskActivitySummary"; width: parent.width; text: root.appModel.diskActivityModel.summary; textFormat: Text.PlainText; color: CyberTheme.muted; font.family: CyberTheme.fontFamily; font.pixelSize: 13 * root.fontScale; wrapMode: Text.Wrap }
        Text { width: parent.width; text: root.appModel.diskActivityModel.aggregateDetail; textFormat: Text.PlainText; color: CyberTheme.muted; font.family: CyberTheme.fontFamily; font.pixelSize: 12 * root.fontScale; wrapMode: Text.Wrap }
        Repeater {
            model: root.appModel.diskActivityModel
            delegate: Column {
                id: disk
                required property string itemKey
                required property string displayName
                required property var percentage
                required property bool available
                required property string detail
                objectName: "diskActivity_" + itemKey
                width: parent.width; spacing: 8
                UsageMeter { width: parent.width; label: disk.displayName; value: disk.available ? disk.percentage : undefined; accent: CyberTheme.violet; fontScale: root.fontScale }
                Text { objectName: "diskActivityDetail_" + disk.itemKey; width: parent.width; text: disk.detail; textFormat: Text.PlainText; color: CyberTheme.muted; font.family: CyberTheme.fontFamily; font.pixelSize: 12 * root.fontScale; wrapMode: Text.Wrap }
            }
        }
        Text { objectName: "diskActivityLastUpdated"; width: parent.width; text: root.appModel.diskActivityModel.lastUpdatedText; textFormat: Text.PlainText; color: CyberTheme.muted; font.family: CyberTheme.fontFamily; font.pixelSize: 12 * root.fontScale; wrapMode: Text.Wrap }
    }
    Rectangle { width: parent.width; height: 1; color: CyberTheme.line }
    Text { width: parent.width; text: qsTr("STORAGE"); color: CyberTheme.violet; font.family: CyberTheme.fontFamily; font.pixelSize: 15 * root.fontScale; font.weight: Font.DemiBold }
    Text { objectName: "storageSummary"; width: parent.width; text: root.appModel.storageModel.summary; textFormat: Text.PlainText; color: CyberTheme.muted; font.family: CyberTheme.fontFamily; font.pixelSize: 13 * root.fontScale; wrapMode: Text.Wrap }
    Repeater {
        model: root.appModel.storageModel
        delegate: Column {
            id: storage
            required property string itemKey
            required property string displayName
            required property var percentage
            required property bool available
            required property string detail
            objectName: "storage_" + itemKey
            width: parent.width; spacing: 8
            UsageMeter { width: parent.width; label: storage.displayName; value: storage.available ? storage.percentage : undefined; accent: CyberTheme.violet; fontScale: root.fontScale }
            Text { objectName: "storageDetail_" + storage.itemKey; width: parent.width; text: storage.detail; textFormat: Text.PlainText; color: CyberTheme.muted; font.family: CyberTheme.fontFamily; font.pixelSize: 13 * root.fontScale; wrapMode: Text.Wrap }
        }
    }
    Text { objectName: "storageLastUpdated"; width: parent.width; text: root.appModel.storageModel.lastUpdatedText; textFormat: Text.PlainText; color: CyberTheme.muted; font.family: CyberTheme.fontFamily; font.pixelSize: 12 * root.fontScale; wrapMode: Text.Wrap }
    Rectangle { width: parent.width; height: 1; color: CyberTheme.line }
    GpuSection { width: parent.width; gpuModel: root.appModel.gpuModel; fontScale: root.fontScale }
    Rectangle { width: parent.width; height: 1; color: CyberTheme.line }
    SensorSection { width: parent.width; sensorModel: root.appModel.sensorModel; detailsVisible: true; fontScale: root.fontScale }
}
