// SPDX-FileCopyrightText: 2026 Leven OS contributors
// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import Design
import PhotosApp.Core

Rectangle {
    id: controls
    property bool slideshow: false
    property bool shown: false
    signal offset(int how_many)
    signal toggleSlideshow()
    signal end()
    function wake() { shown = true; fadeTimer.restart() }
    onVisibleChanged: if (!visible) shown = false
    width: series.width + 2 * Tokens.space1; height: Tokens.sizeTargetTouch
    radius: Tokens.radiusL
    color: Tokens.raised
    opacity: shown || hover.hovered ? 1 : 0
    enabled: opacity > 0
    Behavior on opacity { NumberAnimation { duration: Tokens.durationSmall } }
    Timer { id: fadeTimer; interval: 2000; onTriggered: controls.shown = false }
    HoverHandler { id: hover }
    MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons }
    Row {
        id: series
        anchors.centerIn: parent
        IconButton { character: "toLeft"; hintLabel: qsTr("Previous picture"); enabled: Photos.index > 0; onTapped: controls.offset(-1) }
        IconButton { character: controls.slideshow ? "paused" : "play"; hintLabel: controls.slideshow ? qsTr("Pause slideshow") : qsTr("Start slideshow"); onTapped: controls.toggleSlideshow() }
        IconButton { character: "toRight"; hintLabel: qsTr("Next picture"); enabled: Photos.index < Photos.count - 1; onTapped: controls.offset(1) }
        TextLabel { anchors.verticalCenter: parent.verticalCenter; leftPadding: Tokens.space2; rightPadding: Tokens.space3; text: qsTr("%1 of %2").arg(Photos.index + 1).arg(Photos.count); font.features: ({ "tnum": 1 }) }
        IconButton { character: "shrinkScreen"; hintLabel: qsTr("Leave full screen"); onTapped: controls.end() }
    }
}
