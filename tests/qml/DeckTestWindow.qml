import QtQuick
import QtQuick.Window
import "qrc:/DesktopMonitor" as Deck

// This host is compiled only into verification tools, never the desktop runtime.
Window {
    id: root
    objectName: "desktopMonitorTestWindow"
    required property QtObject appModel
    property real fontScale: 1.0
    property bool redactIdentity: false
    readonly property int panelColumns: content.panelColumns
    readonly property bool fontResourceReady: content.fontResourceReady
    readonly property string telemetryFontFamily: content.telemetryFontFamily
    width: 1440
    height: 940
    minimumWidth: 320
    minimumHeight: 220
    visible: true
    title: appModel.appTitle
    color: "#02050b"

    Deck.DeckContent {
        id: content
        objectName: "deckTestContent"
        anchors.fill: parent
        appModel: root.appModel
        fontScale: root.fontScale
        redactIdentity: root.redactIdentity
    }
}
