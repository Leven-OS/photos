// SPDX-FileCopyrightText: 2026 Leven OS contributors
// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import Design
import PhotosApp.Core

// Photo edits; the original is unchanged until saved
Item {
    id: sidebar
    required property Crop crop
    signal saveOption()
    signal saveAs()
    signal done()
    readonly property bool isPortrait: Photos.size.height > Photos.size.width
    function applyCrop() { const v = crop.cutout; crop.turnedOn = false; Photos.crop_to(v) }

    Bar { id: headline; width: parent.width; text: qsTr("Edit") }
    Row {
        anchors { right: parent.right; rightMargin: Tokens.space1; verticalCenter: headline.verticalCenter }
        IconButton { character: "back"; hintLabel: qsTr("Undo"); enabled: Photos.canUndo && !Photos.saving && !sidebar.crop.turnedOn; onTapped: Photos.back() }
        IconButton { character: "repeat"; hintLabel: qsTr("Redo"); enabled: Photos.canRedo && !Photos.saving && !sidebar.crop.turnedOn; onTapped: Photos.again() }
        IconButton { character: "closeAction"; extent: 16; hintLabel: qsTr("Close editing"); onTapped: sidebar.done() }
    }
    Flickable {
        id: scroll
        anchors { left: parent.left; right: parent.right; top: headline.bottom; bottom: action.top }
        contentHeight: column.height + 2 * Tokens.space3
        acceptedButtons: Qt.NoButton; boundsBehavior: Flickable.StopAtBounds; clip: true
        Column {
            id: column
            x: Tokens.space4; y: Tokens.space3; width: parent.width - 2 * x; spacing: Tokens.space1
            TextLabel { styleName: "male"; text: qsTr("Rotate and flip") }
            Row {
                x: -Tokens.space2; spacing: Tokens.space1
                enabled: !Photos.saving && !sidebar.crop.turnedOn
                IconButton { character: "rotateLeft"; hintLabel: qsTr("Rotate left"); onTapped: Photos.turn(-1) }
                IconButton { character: "rotateRight"; hintLabel: qsTr("Rotate right"); onTapped: Photos.turn(1) }
                IconButton { character: "flipHorizontal"; hintLabel: qsTr("Flip left to right"); onTapped: Photos.flip(false) }
                IconButton { character: "flipVertical"; hintLabel: qsTr("Flip upside down"); onTapped: Photos.flip(true) }
            }
            Item { width: 1; height: Tokens.space2 }
            TextLabel { styleName: "male"; text: qsTr("Crop") }
            Grid {
                id: ratios
                columns: 3; spacing: Tokens.space1
                Repeater {
                    model: [[0, qsTr("Free")], [-1, qsTr("Original")], [1, "1 : 1"], [4 / 3, sidebar.isPortrait ? "3 : 4" : "4 : 3"], [3 / 2, sidebar.isPortrait ? "2 : 3" : "3 : 2"], [16 / 9, sidebar.isPortrait ? "9 : 16" : "16 : 9"]]
                    PushButton {
                        id: ratio
                        required property var modelData
                        readonly property real number: modelData[0] === -1 ? Photos.size.width / Math.max(1, Photos.size.height) : sidebar.isPortrait && modelData[0] > 0 ? 1 / modelData[0] : modelData[0]
                        width: (column.width - 2 * ratios.spacing) / 3; height: Tokens.sizeControl
                        bookmark: true; backdrop: Tokens.is_active
                        chosen: sidebar.crop.turnedOn && sidebar.crop.option === modelData[0]
                        hintLabel: qsTr("Crop, %1").arg(modelData[1])
                        onTapped: { sidebar.crop.option = modelData[0]; sidebar.crop.begin(number) }
                        TextLabel { anchors.centerIn: parent; text: ratio.modelData[1]; font.features: ({ "tnum": 1 }) }
                    }
                }
            }
            Row {
                visible: sidebar.crop.turnedOn
                spacing: Tokens.space2; topPadding: Tokens.space1
                TextButton { main: true; hintLabel: qsTr("Apply crop"); onTapped: sidebar.applyCrop() }
                TextButton { backdrop: "transparent"; hintLabel: qsTr("Cancel"); onTapped: sidebar.crop.turnedOn = false }
            }
            Item { width: 1; height: Tokens.space2 }
            Repeater {
                model: [["brightness", qsTr("Brightness")], ["contrast", qsTr("Contrast")]]
                Column {
                    id: light
                    required property var modelData
                    readonly property int value: Photos[modelData[0]]
                    width: column.width
                    enabled: !Photos.saving && !sidebar.crop.turnedOn; opacity: enabled ? 1 : 0.45
                    Item {
                        width: parent.width; height: description.height
                        TextLabel { id: description; styleName: "male"; text: light.modelData[1] }
                        TextLabel { anchors.right: parent.right; styleName: "male"; text: (light.value > 0 ? "+" : "") + light.value; font.features: ({ "tnum": 1 }) }
                    }
                    SliderBar {
                        width: parent.width
                        least: -100; most: 100; defaults: 0; step: 2
                        value: light.value; hintLabel: light.modelData[1]
                        onChange: h => light.modelData[0] === "brightness" ? Photos.light(h, Photos.contrast) : Photos.light(Photos.brightness, h)
                    }
                }
            }
        }
    }
    Offset { anchors { right: parent.right; top: scroll.top; bottom: scroll.bottom } place: scroll.contentY; total: scroll.contentHeight; window: scroll.height; onTo: p => scroll.contentY = p }
    Item {
        id: action
        anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
        height: Tokens.sizeMenuFooter
        Row {
            anchors { left: parent.left; leftMargin: Tokens.space4; verticalCenter: parent.verticalCenter }
            spacing: Tokens.space2
            enabled: !Photos.saving && !sidebar.crop.turnedOn
            TextButton { main: enabled; hintLabel: qsTr("Save as…"); enabled: Photos.changed && parent.enabled; onTapped: sidebar.saveAs() }
            TextButton { hintLabel: qsTr("Save"); backdrop: Tokens.is_active; enabled: Photos.changed && parent.enabled; onTapped: sidebar.saveOption() }
        }
    }
    Rectangle { anchors.fill: parent; z: -1; color: Tokens.card }
}
