// SPDX-FileCopyrightText: 2026 Leven OS contributors
// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import Design
import PhotosApp.Core

Rectangle {
    id: pas
    signal chosenCount(int index)
    height: 64
    color: Tokens.bar
    ListView {
        id: list
        anchors { fill: parent; leftMargin: Tokens.space1; rightMargin: Tokens.space1; topMargin: Tokens.space1 + 1; bottomMargin: Tokens.space1 }
        orientation: ListView.Horizontal
        model: Photos.list
        currentIndex: Photos.index
        spacing: 2
        acceptedButtons: Qt.NoButton
        boundsBehavior: Flickable.StopAtBounds
        highlightRangeMode: ListView.ApplyRange
        preferredHighlightBegin: (width - height) / 2; preferredHighlightEnd: (width + height) / 2
        highlightMoveDuration: Tokens.durationMedium; highlightMoveVelocity: -1
        cacheBuffer: 400
        Accessible.role: Accessible.List
        Accessible.name: qsTr("Pictures in this folder")
        delegate: Item {
            id: entry
            required property int index
            required property string preview
            required property string label
            required property url address
            readonly property bool thisOne: index === Photos.index
            width: list.height; height: list.height
            Accessible.role: Accessible.ListItem
            Accessible.name: label
            Accessible.selected: thisOne
            Accessible.onPressAction: pas.chosenCount(index)
            Rectangle { anchors { fill: picture; margins: 0 } visible: picture.status !== Image.Ready; color: Tokens.lowered; Character { visible: picture.status === Image.Error; anchors.centerIn: parent; name: "picture"; tint: Tokens.text2 } }
            Image {
                id: picture
                anchors { fill: parent; bottomMargin: 5 }
                source: entry.preview; asynchronous: true; fillMode: Image.PreserveAspectCrop; clip: true; mipmap: true
                sourceSize: Qt.size(128, 128)
                opacity: entry.thisOne || mouse.containsMouse ? 1 : 0.7
            }
            Rectangle { visible: entry.thisOne; anchors { bottom: parent.bottom; left: parent.left; right: parent.right } height: 2; radius: 1; color: Tokens.accent }
            Item { id: ghost; Drag.active: mouse.drag.active; Drag.dragType: Drag.Automatic; Drag.supportedActions: Qt.CopyAction; Drag.mimeData: ({ "text/uri-list": entry.address.toString() }) }
            MouseArea { id: mouse; anchors.fill: parent; hoverEnabled: true; drag.target: ghost; onClicked: pas.chosenCount(entry.index) }
        }
        WheelHandler { onWheel: u => list.contentX = Math.max(list.originX, Math.min(list.contentX - (u.angleDelta.y || u.angleDelta.x), list.originX + Math.max(0, list.contentWidth - list.width))) }
    }
}
