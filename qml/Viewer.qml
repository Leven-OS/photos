// SPDX-FileCopyrightText: 2026 Leven OS contributors
// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import Design
import PhotosApp.Core

Item {
    id: viewer
    property bool wholeScreen: false
    property bool isEditing: false
    property bool hideIndicator: false
    readonly property alias canvas: canvas
    readonly property alias crop: crop
    signal offset(int how_many)
    signal rightClick(real x, real y)
    signal mouseMotion()
    function zoom_in(times) { canvas.zoom_in(canvas.width / 2, canvas.height / 2, times) }

    Rectangle { anchors.fill: parent; color: Tokens.palettes.stone[viewer.wholeScreen || Tokens.dark ? "dark" : "light"].backdrop }
    Canvas {
        id: canvas
        anchors.fill: parent
        photos: Photos
        margin: viewer.wholeScreen ? 0 : crop.turnedOn ? Tokens.space5 : Tokens.space3
        checkerA: Tokens.palettes.stone[Tokens.dark ? "dark" : "light"].sidebar
        checkerB: Tokens.palettes.stone[Tokens.dark ? "dark" : "light"].backdrop
        Accessible.role: Accessible.Graphic
        Accessible.name: Photos.label
    }
    MouseArea {
        id: mouse
        property point od
        property real remainder: 0
        anchors.fill: parent
        hoverEnabled: true
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        cursorShape: viewer.hideIndicator ? Qt.BlankCursor : !Photos.hasImage || canvas.fits ? Qt.ArrowCursor : pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor
        onPressed: u => od = Qt.point(u.x, u.y)
        onPositionChanged: u => {
            viewer.mouseMotion()
            if (!(pressedButtons & Qt.LeftButton)) return
            canvas.drag(u.x - od.x, u.y - od.y)
            od = Qt.point(u.x, u.y)
        }
        onClicked: u => { if (u.button === Qt.RightButton) viewer.rightClick(u.x, u.y) }
        onDoubleClicked: u => { if (u.button === Qt.LeftButton) canvas.toggle(u.x, u.y) }
        onWheel: u => {
            const o = u.angleDelta.y
            if (u.modifiers & Qt.ControlModifier) { canvas.zoom_in(u.x, u.y, Math.pow(1.2, o / 120)); return }
            if (!canvas.fits) { canvas.drag(u.angleDelta.x / 2, o / 2); return }
            if (viewer.isEditing) return
            remainder = remainder * o < 0 ? o : remainder + o
            if (Math.abs(remainder) >= 120) { viewer.offset(remainder > 0 ? -1 : 1); remainder = 0 }
        }
    }
    PinchHandler {
        target: null
        onScaleChanged: d => canvas.zoom_in(centroid.position.x, centroid.position.y, d)
    }
    TextLabel { visible: Photos.loading && !Photos.hasImage && longWait.uz; anchors.centerIn: parent; text: qsTr("Opening the picture…"); color: Tokens.text2 }
    Timer { id: longWait; property bool uz: false; interval: 350; running: Photos.loading; onRunningChanged: if (running) uz = false; onTriggered: uz = true }
    Column {
        visible: Photos.error !== ""
        x: Tokens.space5; y: Tokens.space5
        width: Math.min(520, parent.width - 2 * x)
        spacing: Tokens.space1
        TextLabel { width: parent.width; styleName: "headline"; text: qsTr("%1 can't be shown").arg(Photos.label); wrapMode: Text.Wrap; color: viewer.wholeScreen ? Tokens.palettes.stone.dark.text : Tokens.text }
        TextLabel { width: parent.width; text: Photos.error; wrapMode: Text.Wrap; color: viewer.wholeScreen ? Tokens.palettes.stone.dark.text2 : Tokens.text2 }
        Accessible.role: Accessible.AlertMessage
        Accessible.name: Photos.error
    }
    Crop { id: crop; anchors.fill: parent; spot: canvas.spot; photo: Photos.size }
}
