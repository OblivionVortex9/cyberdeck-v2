pragma Singleton
import QtQuick

QtObject {
    readonly property color background: "#02050b"
    readonly property color panel: "#eb030912"
    readonly property color line: "#234454"
    readonly property color cyan: "#00f5ff"
    readonly property color magenta: "#ff0088"
    readonly property color green: "#39ff88"
    readonly property color usageGreen: "#62ffae"
    readonly property color violet: "#8a5cff"
    readonly property color blue: "#26a8ff"
    readonly property color text: "#e2f2ff"
    readonly property color muted: "#9bb5c8"
    readonly property color warning: "#ffd166"
    readonly property color hot: "#ff963f"
    readonly property color critical: "#ff525e"
    readonly property FontLoader regularFont: FontLoader {
        source: Qt.resolvedUrl("fonts/JetBrainsMono-Regular.ttf")
    }
    readonly property FontLoader boldFont: FontLoader {
        source: Qt.resolvedUrl("fonts/JetBrainsMono-Bold.ttf")
    }
    readonly property bool fontsReady: regularFont.status === FontLoader.Ready
                                       && boldFont.status === FontLoader.Ready
    readonly property string fontFamily: regularFont.status === FontLoader.Ready
                                         ? regularFont.name : "monospace"

    // Preserve the precise reading while the visual bar uses whole cells.
    function percentText(value) {
        if (typeof value !== "number" || !isFinite(value) || value < 0 || value > 100)
            return "N/A";
        var parts = value.toFixed(2).split(".");
        while (parts[0].length < 3) parts[0] = "0" + parts[0];
        return parts[0] + "." + parts[1] + "%";
    }

    function filledUsageCells(value) {
        if (typeof value !== "number" || !isFinite(value) || value < 0 || value > 100)
            return 0;
        var scaled = 16 * value / 100;
        var lower = Math.floor(scaled);
        // V1's Python round uses ties to even, rather than JavaScript's ties up.
        if (scaled - lower === 0.5) return lower % 2 === 0 ? lower : lower + 1;
        return Math.round(scaled);
    }
}
