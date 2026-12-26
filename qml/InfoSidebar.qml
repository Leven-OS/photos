// SPDX-FileCopyrightText: 2026 Leven OS contributors
// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import Design
import PhotosApp.Core

Item {
    id: sidebar
    Bar { id: headline; width: parent.width; text: qsTr("Details") }
    Flickable {
        id: scroll
        anchors { left: parent.left; right: parent.right; top: headline.bottom; bottom: parent.bottom }
        contentHeight: column.height + 2 * Tokens.space3
        acceptedButtons: Qt.NoButton; boundsBehavior: Flickable.StopAtBounds; clip: true
        Column {
            id: column
            x: Tokens.space4; y: Tokens.space3; width: parent.width - 2 * x; spacing: Tokens.space3
            Repeater {
                model: (Photos.hasImage ? [{ label: qsTr("Dimensions"), value: qsTr("%1 × %2").arg(Photos.size.width).arg(Photos.size.height) }] : []).concat(Photos.details)
                Column {
                    id: detail
                    required property var modelData
                    width: column.width; spacing: 2
                    Accessible.role: Accessible.StaticText
                    Accessible.name: modelData.label + ": " + modelData.value
                    TextLabel { styleName: "male"; text: detail.modelData.label; opacity: 0.8 }
                    TextLabel { width: parent.width; text: detail.modelData.value; wrapMode: Text.Wrap; font.features: ({ "tnum": 1 }) }
                }
            }
        }
    }
    Offset { anchors { right: parent.right; top: scroll.top; bottom: scroll.bottom } place: scroll.contentY; total: scroll.contentHeight; window: scroll.height; onTo: p => scroll.contentY = p }
    Rectangle { anchors.fill: parent; z: -1; color: Tokens.card }
}
