import QtQuick
import QtQuick.Layouts

Item {
    id: root
    objectName: "detailsPane"
    property string kind: ""
    property real fontScale: 1.0
    property Component contentComponent
    signal closeRequested()
    visible: kind.length > 0
    function focusContent() { if (visible) scroll.forceActiveFocus(Qt.TabFocusReason); }
    function clampScroll() {
        if (!visible) return;
        var maximum = Math.max(0, scroll.contentHeight - scroll.height);
        var position = Math.max(0, Math.min(maximum, scroll.contentY));
        if (position !== scroll.contentY) {
            scroll.cancelFlick();
            scroll.contentY = position;
        }
    }
    onKindChanged: { scroll.contentY = 0; if (visible) Qt.callLater(focusContent); }
    Keys.onEscapePressed: root.closeRequested()
    Rectangle {
        objectName: "detailsBackdrop"
        anchors.fill: parent; color: "#bb01050a"
        // Only these outside regions can dismiss. A pane/control tap cannot
        // also be observed by a full-surface passive backdrop handler.
        MouseArea {
            objectName: "detailsBackdropTop"
            width: parent.width; height: Math.max(0, panel.y)
            acceptedButtons: Qt.AllButtons
            onClicked: function(mouse) { if (mouse.button === Qt.LeftButton) root.closeRequested(); }
            onWheel: function(wheel) { wheel.accepted = true; }
        }
        MouseArea {
            objectName: "detailsBackdropBottom"
            y: panel.y + panel.height; width: parent.width
            height: Math.max(0, parent.height - y)
            acceptedButtons: Qt.AllButtons
            onClicked: function(mouse) { if (mouse.button === Qt.LeftButton) root.closeRequested(); }
            onWheel: function(wheel) { wheel.accepted = true; }
        }
        MouseArea {
            objectName: "detailsBackdropLeft"
            y: panel.y; width: Math.max(0, panel.x); height: panel.height
            acceptedButtons: Qt.AllButtons
            onClicked: function(mouse) { if (mouse.button === Qt.LeftButton) root.closeRequested(); }
            onWheel: function(wheel) { wheel.accepted = true; }
        }
        MouseArea {
            objectName: "detailsBackdropRight"
            x: panel.x + panel.width; y: panel.y
            width: Math.max(0, parent.width - x); height: panel.height
            acceptedButtons: Qt.AllButtons
            onClicked: function(mouse) { if (mouse.button === Qt.LeftButton) root.closeRequested(); }
            onWheel: function(wheel) { wheel.accepted = true; }
        }
    }
    Rectangle {
        id: panel
        objectName: "detailsPanelSurface"
        x: Math.max(12, (root.width - width) / 2)
        y: Math.max(12, (root.height - height) / 2)
        width: Math.max(100, Math.min(1020, root.width - 2 * (root.width < 600 ? 12 : 32)))
        height: Math.max(100, root.height - 2 * (root.height < 500 ? 12 : 32))
        color: "transparent"; border.color: CyberTheme.cyan; border.width: 1
        HologramSurface {
            anchors.fill: parent
            baseColor: "#040c15"
            baseOpacity: 251 / 255
            cornerCut: 0
            textureStrength: 0.6
            fontScale: root.fontScale
        }
        ColumnLayout {
            z: 1
            anchors.fill: parent; anchors.margins: root.width < 600 ? 14 : 24
            spacing: 16
            RowLayout {
                Layout.fillWidth: true; spacing: 14
                Text {
                    Layout.fillWidth: true; Layout.minimumWidth: 0
                    text: root.kind === "hardware" ? qsTr("HARDWARE // ALL READINGS") : root.kind === "uplink" ? qsTr("UPLINK // ALL CONNECTIONS") : root.kind === "workspace" ? qsTr("WORKSPACE // DETAILS") : qsTr("CONNECTION // CHECK DETAILS")
                    textFormat: Text.PlainText; color: CyberTheme.cyan
                    font.family: CyberTheme.fontFamily; font.pixelSize: 16 * root.fontScale
                    font.weight: Font.DemiBold; wrapMode: Text.Wrap
                }
                ActionButton { objectName: "detailsCloseButton"; text: qsTr("CLOSE"); fontScale: root.fontScale; onClicked: root.closeRequested() }
            }
            Rectangle { Layout.fillWidth: true; height: 1; color: CyberTheme.line }
            Flickable {
                id: scroll
                objectName: "detailsFlickable"
                Layout.fillWidth: true; Layout.fillHeight: true; Layout.minimumHeight: 0
                clip: true; contentWidth: width
                contentHeight: detailLoader.item ? detailLoader.item.implicitHeight + 12 : 0
                boundsBehavior: Flickable.StopAtBounds
                flickableDirection: Flickable.VerticalFlick
                activeFocusOnTab: true; pixelAligned: true
                onContentHeightChanged: Qt.callLater(root.clampScroll)
                onHeightChanged: Qt.callLater(root.clampScroll)
                Accessible.role: Accessible.Pane
                Accessible.name: qsTr("All readings. Scroll for details.")
                Keys.onPressed: function(event) {
                    var position = contentY, lineStep = 48 * root.fontScale;
                    switch (event.key) {
                    case Qt.Key_Up: position -= lineStep; break;
                    case Qt.Key_Down: position += lineStep; break;
                    case Qt.Key_PageUp: position -= Math.max(lineStep, height * 0.8); break;
                    case Qt.Key_PageDown: position += Math.max(lineStep, height * 0.8); break;
                    case Qt.Key_Home: position = 0; break;
                    case Qt.Key_End: position = contentHeight - height; break;
                    case Qt.Key_Escape: root.closeRequested(); event.accepted = true; return;
                    default: event.accepted = false; return;
                    }
                    contentY = Math.max(0, Math.min(Math.max(0, contentHeight - height), position));
                    event.accepted = true;
                }
                Loader {
                    id: detailLoader
                    objectName: "detailsContentLoader"
                    width: scroll.width - 12
                    active: root.visible
                    sourceComponent: root.contentComponent
                }
                Rectangle {
                    x: scroll.contentX + scroll.width - 3
                    y: scroll.contentY
                    width: 3; height: scroll.height; color: CyberTheme.line
                    visible: scroll.contentHeight > scroll.height
                    Rectangle {
                        width: parent.width
                        height: Math.min(parent.height, Math.max(24, parent.height * scroll.height / scroll.contentHeight))
                        y: Math.max(0, Math.min(parent.height - height, scroll.contentY / Math.max(1, scroll.contentHeight - scroll.height) * (parent.height - height)))
                        color: CyberTheme.cyan
                    }
                }
            }
        }
    }
}
