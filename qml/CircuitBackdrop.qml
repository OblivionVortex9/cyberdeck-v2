import QtQuick

Rectangle {
    id: root
    objectName: "desktopBackdrop"
    color: CyberTheme.background
    clip: true
    // An embedded, unchanged copy of the user-authorized v1 wallpaper.
    // No dependency on a particular user's home, wallpaper setting or checkout.
    Image {
        objectName: "desktopWallpaper"
        anchors.fill: parent
        source: Qt.resolvedUrl("images/CyberpunkNeon.png")
        fillMode: Image.PreserveAspectCrop
        horizontalAlignment: Image.AlignHCenter
        verticalAlignment: Image.AlignVCenter
        asynchronous: true
        cache: true
        smooth: true
        mipmap: true
    }
}
