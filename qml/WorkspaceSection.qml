import QtQuick

Column {
    id: root
    required property QtObject workspaceModel
    property real fontScale: 1.0
    property bool redactIdentity: false
    spacing: 14

    Text {
        width: parent.width
        text: qsTr("SESSION // IDENTITY")
        textFormat: Text.PlainText
        color: CyberTheme.violet
        font.family: CyberTheme.fontFamily
        font.pixelSize: 10 * root.fontScale
        font.weight: Font.DemiBold
        font.letterSpacing: 1.3
        wrapMode: Text.Wrap
    }

    Text {
        objectName: "workspaceUser"
        width: parent.width
        text: root.redactIdentity ? qsTr("User hidden for capture")
            : root.workspaceModel.userAvailable
              ? qsTr("Welcome, %1").arg(root.workspaceModel.displayName) : qsTr("Welcome")
        textFormat: Text.PlainText
        color: CyberTheme.cyan
        font.family: CyberTheme.fontFamily
        font.pixelSize: 23 * root.fontScale
        font.weight: Font.DemiBold
        wrapMode: Text.Wrap
    }
    Text {
        objectName: "workspaceSummary"
        width: parent.width
        text: root.workspaceModel.summary
        textFormat: Text.PlainText
        color: root.workspaceModel.stale ? "#ffd18c" : CyberTheme.muted
        font.family: CyberTheme.fontFamily
        font.pixelSize: 12 * root.fontScale
        wrapMode: Text.Wrap
    }
    Text {
        objectName: "workspacePrivacyNotice"
        width: parent.width
        visible: root.redactIdentity
        text: qsTr("User and device names are hidden in this capture.")
        textFormat: Text.PlainText
        color: CyberTheme.violet
        font.family: CyberTheme.fontFamily
        font.pixelSize: 11 * root.fontScale
        wrapMode: Text.Wrap
    }
    Rectangle { width: parent.width; height: 1; color: CyberTheme.line }
    MetricRow {
        objectName: "workspaceAccount"
        width: parent.width
        label: qsTr("Account")
        valueText: root.redactIdentity ? qsTr("User hidden for capture")
            : root.workspaceModel.userAvailable ? root.workspaceModel.username : qsTr("Unavailable")
        fontScale: root.fontScale
    }
    Text {
        objectName: "workspaceUserDetail"
        width: parent.width
        visible: !root.redactIdentity && text.length > 0
        text: root.redactIdentity ? "" : root.workspaceModel.userDetail
        textFormat: Text.PlainText
        color: CyberTheme.muted
        font.family: CyberTheme.fontFamily
        font.pixelSize: 11 * root.fontScale
        wrapMode: Text.Wrap
    }
    MetricRow {
        objectName: "workspaceDevice"
        width: parent.width
        label: qsTr("Device")
        valueText: root.redactIdentity ? qsTr("Device hidden for capture")
            : root.workspaceModel.deviceAvailable ? root.workspaceModel.deviceName : qsTr("Unavailable")
        fontScale: root.fontScale
    }
    Text {
        objectName: "workspaceDeviceDetail"
        width: parent.width
        visible: !root.redactIdentity && text.length > 0
        text: root.redactIdentity ? "" : root.workspaceModel.deviceDetail
        textFormat: Text.PlainText
        color: CyberTheme.muted
        font.family: CyberTheme.fontFamily
        font.pixelSize: 11 * root.fontScale
        wrapMode: Text.Wrap
    }
    MetricRow {
        objectName: "workspaceUptime"
        width: parent.width
        label: qsTr("System uptime")
        valueText: root.workspaceModel.uptimeAvailable ? root.workspaceModel.uptimeText : qsTr("Unavailable")
        fontScale: root.fontScale
    }
    Text {
        objectName: "workspaceUptimeDetail"
        width: parent.width
        text: root.workspaceModel.uptimeDetail
        textFormat: Text.PlainText
        color: CyberTheme.muted
        font.family: CyberTheme.fontFamily
        font.pixelSize: 11 * root.fontScale
        wrapMode: Text.Wrap
        visible: text.length > 0
    }
    Rectangle { width: parent.width; height: 1; color: CyberTheme.line }
    MetricRow {
        objectName: "workspaceLocalTime"
        width: parent.width
        label: qsTr("Local time")
        valueText: root.workspaceModel.localTimeText
        fontScale: root.fontScale
    }
    MetricRow {
        objectName: "workspaceLocalDate"
        width: parent.width
        label: qsTr("Local date")
        valueText: root.workspaceModel.localDateText
        fontScale: root.fontScale
    }
    MetricRow {
        objectName: "workspaceTimeZone"
        width: parent.width
        label: qsTr("Time zone")
        valueText: root.workspaceModel.timeZoneText
        fontScale: root.fontScale
    }
    Text {
        objectName: "workspaceLastUpdated"
        width: parent.width
        text: root.workspaceModel.lastUpdatedText
        textFormat: Text.PlainText
        color: CyberTheme.muted
        font.family: CyberTheme.fontFamily
        font.pixelSize: 11 * root.fontScale
        wrapMode: Text.Wrap
    }
}
