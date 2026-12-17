import QtQuick

Column {
    id: root
    required property QtObject appModel
    property real fontScale: 1.0
    property bool redactIdentity: false
    signal viewAllRequested(var opener)
    spacing: 12
    Text {
        objectName: "appTitleLabel"
        width: parent.width; text: qsTr("KHALIBUR TECHNOLOGIES")
        textFormat: Text.PlainText; color: CyberTheme.violet
        font.family: CyberTheme.fontFamily; font.pixelSize: 12 * root.fontScale
        font.letterSpacing: 1.2; font.capitalization: Font.AllUppercase
        horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
    }
    Rectangle {
        objectName: "workspaceHeaderDivider"
        anchors.horizontalCenter: parent.horizontalCenter
        width: Math.min(140 * root.fontScale, parent.width)
        height: 1
        color: CyberTheme.line
        Rectangle {
            anchors.horizontalCenter: parent.horizontalCenter
            width: Math.min(36 * root.fontScale, parent.width); height: 1
            color: CyberTheme.cyan
        }
    }
    Text {
        objectName: "workspaceUser"
        width: parent.width
        text: root.redactIdentity ? qsTr("Your workspace") : root.appModel.workspaceModel.userAvailable ? qsTr("Welcome, %1").arg(root.appModel.workspaceModel.displayName) : qsTr("Your workspace")
        textFormat: Text.PlainText; color: CyberTheme.cyan
        font.family: CyberTheme.fontFamily; font.pixelSize: 21 * root.fontScale
        font.weight: Font.DemiBold; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
    }
    Text {
        objectName: "workspaceDevice"
        width: parent.width
        text: (root.redactIdentity ? qsTr("This device") : root.appModel.workspaceModel.deviceName) + "  /  " + (root.appModel.workspaceModel.uptimeAvailable ? qsTr("Up %1").arg(root.appModel.workspaceModel.uptimeText) : qsTr("Uptime unavailable"))
        textFormat: Text.PlainText; color: CyberTheme.muted
        font.family: CyberTheme.fontFamily; font.pixelSize: 13 * root.fontScale
        horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
    }
    ActionButton {
        id: viewAllButton
        objectName: "workspaceViewAllButton"
        anchors.horizontalCenter: parent.horizontalCenter
        text: qsTr("SESSION DETAILS"); fontScale: root.fontScale
        onClicked: root.viewAllRequested(viewAllButton)
    }
}
