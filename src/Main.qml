import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

ApplicationWindow {
    id: win
    width: 960
    height: 680
    minimumWidth: 720
    minimumHeight: 460
    visible: true
    title: "Omatex"
    color: theme.background

    Material.theme: theme.light ? Material.Light : Material.Dark
    Material.accent: theme.accent
    Material.background: theme.background
    Material.foreground: theme.foreground
    font.pixelSize: theme.textSize + 2

    readonly property bool rightToLeft: Qt.application.layoutDirection === Qt.RightToLeft
    // What was just copied, for a moment: "source", "svg", "png", "failed" or "".
    property string copied: ""

    // Closing the last window ends the app, except while it still holds the
    // clipboard, so quitting closes the window rather than calling Qt.quit().
    Shortcut { sequence: "Ctrl+Q"; onActivated: win.close() }
    Shortcut { sequence: "Ctrl+W"; onActivated: win.close() }
    Shortcut { sequence: "F1"; onActivated: help.toggle() }
    Shortcut { sequence: "Ctrl+?"; onActivated: help.toggle() }
    Shortcut { sequence: "Ctrl+P"; onActivated: backend.copyPng() }
    Shortcut { sequence: "Ctrl+G"; onActivated: backend.copySvg() }
    Shortcut { sequence: "Ctrl+Shift+C"; onActivated: backend.copySource() }
    Shortcut { sequence: "Ctrl+L"; onActivated: backend.latex = !backend.latex }
    Shortcut { sequence: "Ctrl+I"; onActivated: backend.color = Qt.colorEqual(backend.color, "black") ? "white" : "black" }
    Shortcut { sequence: "Ctrl+T"; onActivated: backend.transparent = !backend.transparent }

    Timer { id: copiedTimer; interval: 2500; onTriggered: win.copied = "" }
    Connections {
        target: backend
        function onCopied(what) { win.copied = what; copiedTimer.restart() }
        function onCopyFailed() { win.copied = "failed"; copiedTimer.restart() }
        function onSourceChanged() { if (editor.text !== backend.source) editor.text = backend.source }
    }

    component Action: Button {
        id: action
        focusPolicy: Qt.NoFocus
        padding: 10
        leftPadding: 16
        rightPadding: 16
        font.pixelSize: win.font.pixelSize
        font.capitalization: Font.MixedCase
        background: Rectangle {
            radius: theme.radius
            color: action.highlighted && action.enabled ? theme.accent
                                                        : theme.colors.lighter_background || theme.background
            border.color: action.highlighted && action.enabled ? theme.accent : theme.colors.selection
            opacity: action.down ? 0.7 : action.hovered ? 0.85 : 1
        }
        // A highlighted button colors its caption by Material's own rule, so
        // it can't read on every accent.
        contentItem: Label {
            text: action.text
            font: action.font
            color: action.highlighted && action.enabled ? theme.accentForeground : theme.foreground
            opacity: action.enabled ? 1 : 0.4
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
        }
    }

    component Swatch: Rectangle {
        id: swatch
        required property string ink
        required property string label
        readonly property bool chosen: Qt.colorEqual(backend.color, ink)
        implicitWidth: 26
        implicitHeight: 26
        radius: 13
        color: ink
        border.width: chosen ? 3 : 1
        border.color: chosen ? theme.accent : theme.colors.muted
        Accessible.role: Accessible.RadioButton
        Accessible.name: label
        Accessible.checked: chosen
        MouseArea {
            anchors.fill: parent
            cursorShape: Qt.PointingHandCursor
            onClicked: backend.color = swatch.ink
        }
    }

    Item {
        anchors.fill: parent
        LayoutMirroring.enabled: win.rightToLeft
        LayoutMirroring.childrenInherit: true

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 16
            spacing: 10

            // The preview, on the paper the copy will be seen on: its own
            // background, or a checkered one when it has none.
            Rectangle {
                id: paper
                Layout.fillWidth: true
                Layout.fillHeight: true
                radius: theme.radius
                color: backend.paper
                border.color: theme.colors.selection
                clip: true

                Image {
                    anchors.fill: parent
                    anchors.margins: 1
                    visible: backend.transparent
                    source: "qrc:/checker.svg"
                    fillMode: Image.Tile
                }
                Image {
                    id: preview
                    objectName: "preview"
                    // Half the copy's pixels is a comfortable reading size; a
                    // larger equation shrinks to fit.
                    readonly property real fit: Math.min(0.5, (paper.width - 48) / Math.max(1, implicitWidth),
                                                         (paper.height - 48) / Math.max(1, implicitHeight))
                    anchors.centerIn: parent
                    width: implicitWidth * fit
                    height: implicitHeight * fit
                    source: backend.preview
                    cache: false
                    mipmap: true
                    opacity: backend.error === "" ? 1 : 0.35
                }
                Label {
                    objectName: "empty"
                    anchors.centerIn: parent
                    width: parent.width - 48
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    visible: backend.preview === "" && backend.error === ""
                    text: qsTr("Type an equation below")
                    color: Qt.colorEqual(backend.paper, "white") ? "#5c5c66" : "#a0a0a8"
                    font.pixelSize: theme.textSize + 6
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                Action {
                    objectName: "latex"
                    text: "LaTeX"
                    highlighted: backend.latex
                    onClicked: backend.latex = true
                }
                Action {
                    objectName: "typst"
                    text: "Typst"
                    highlighted: !backend.latex
                    onClicked: backend.latex = false
                }
                Item { Layout.fillWidth: true }
                Label { text: qsTr("Color") }
                Swatch { objectName: "black"; ink: "#000000"; label: qsTr("Black") }
                Swatch { objectName: "white"; ink: "#ffffff"; label: qsTr("White") }
                TextField {
                    id: hex
                    objectName: "hex"
                    // Hex colors read left to right in every language.
                    LayoutMirroring.enabled: false
                    Layout.preferredWidth: theme.textSize * 8
                    Layout.preferredHeight: 40
                    font.family: "monospace"
                    font.pixelSize: win.font.pixelSize
                    maximumLength: 7
                    validator: RegularExpressionValidator { regularExpression: /#?[0-9a-fA-F]{6}/ }
                    Accessible.name: qsTr("Color")
                    text: backend.color
                    onTextEdited: if (acceptableInput) backend.color = text.startsWith("#") ? text : "#" + text
                    onAccepted: editor.forceActiveFocus()
                    // Typing breaks the binding to the color, so leaving the
                    // field restores it.
                    onActiveFocusChanged: if (!activeFocus) text = Qt.binding(() => backend.color.toString())
                    KeyNavigation.tab: editor
                    KeyNavigation.backtab: editor
                }
                CheckBox {
                    objectName: "transparent"
                    text: qsTr("Transparent")
                    focusPolicy: Qt.NoFocus
                    font.pixelSize: win.font.pixelSize
                    checked: backend.transparent
                    onToggled: {
                        backend.transparent = checked
                        checked = Qt.binding(() => backend.transparent)
                    }
                }
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: Math.max(110, win.height * 0.22)
                radius: theme.radius
                color: theme.colors.lighter_background || theme.background
                border.color: editor.activeFocus ? theme.accent : theme.colors.selection
                clip: true

                ScrollView {
                    anchors.fill: parent
                    anchors.margins: 2
                    // A focus scope: without its own focus the editor's never
                    // becomes the window's.
                    focus: true

                    TextArea {
                        id: editor
                        objectName: "editor"
                        // Math source reads left to right in every language.
                        LayoutMirroring.enabled: false
                        LayoutMirroring.childrenInherit: true
                        focus: true
                        // Material sets each side, so padding alone loses.
                        topPadding: 12
                        bottomPadding: 12
                        leftPadding: 12
                        rightPadding: 12
                        background: null
                        font.family: "monospace"
                        font.pixelSize: theme.textSize + 4
                        wrapMode: TextEdit.Wrap
                        textFormat: TextEdit.PlainText
                        selectByMouse: true
                        text: backend.source
                        Accessible.name: qsTr("Equation")
                        onTextChanged: backend.source = text
                        // Last time's equation is carried on from its end.
                        Component.onCompleted: cursorPosition = length
                        KeyNavigation.priority: KeyNavigation.BeforeItem
                        KeyNavigation.tab: hex
                        KeyNavigation.backtab: hex

                        Label {
                            x: 12
                            y: 12
                            visible: editor.length === 0 && editor.preeditText === ""
                            text: backend.latex ? "e^{i\\pi} + 1 = 0" : "e^(i pi) + 1 = 0"
                            font: editor.font
                            opacity: 0.4
                        }
                    }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                Label {
                    objectName: "status"
                    Layout.fillWidth: true
                    // Room for two lines always, so an error moves nothing.
                    Layout.preferredHeight: fontMetrics.height * 2
                    verticalAlignment: Text.AlignVCenter
                    wrapMode: Text.Wrap
                    maximumLineCount: 2
                    elide: Text.ElideRight
                    textFormat: Text.PlainText
                    color: backend.error !== "" || win.copied === "failed" ? theme.colors.red : theme.foreground
                    text: backend.error !== "" ? backend.error
                        : win.copied === "source" ? qsTr("Copied the source")
                        : win.copied === "svg" ? qsTr("Copied as SVG")
                        : win.copied === "png" ? qsTr("Copied as PNG")
                        : win.copied === "failed" ? qsTr("The equation couldn't be copied")
                        : backend.notice !== "" ? backend.notice
                        : qsTr("F1 shows the shortcuts")
                    FontMetrics { id: fontMetrics; font: win.font }
                }
                Action {
                    objectName: "copySource"
                    text: qsTr("Copy source")
                    enabled: backend.source.trim() !== ""
                    onClicked: backend.copySource()
                }
                Action {
                    objectName: "copySvg"
                    text: qsTr("Copy SVG")
                    enabled: backend.canCopy
                    onClicked: backend.copySvg()
                }
                Action {
                    objectName: "copyPng"
                    text: qsTr("Copy PNG")
                    highlighted: true
                    enabled: backend.canCopy
                    onClicked: backend.copyPng()
                }
            }
        }
    }

    Popup {
        id: help
        objectName: "help"
        function toggle() { opened ? close() : open() }
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        padding: 24
        onClosed: editor.forceActiveFocus()
        background: Rectangle {
            color: theme.background
            border.color: theme.colors.selection
            radius: theme.radius
        }

        ColumnLayout {
            spacing: 8
            // A popup is not an Item and doesn't inherit the window's
            // mirroring, so its content opts in.
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            Repeater {
                model: [
                    { keys: "Ctrl+P", action: qsTr("Copy PNG") },
                    { keys: "Ctrl+G", action: qsTr("Copy SVG") },
                    { keys: "Ctrl+Shift+C", action: qsTr("Copy source") },
                    { keys: "Ctrl+L", action: qsTr("Switch between LaTeX and Typst") },
                    { keys: "Ctrl+I", action: qsTr("Switch between black and white") },
                    { keys: "Ctrl+T", action: qsTr("Transparent or filled background") },
                    { keys: "F1, Ctrl+?", action: qsTr("Show or hide the shortcuts") },
                    { keys: "Ctrl+Q, Ctrl+W", action: qsTr("Quit") }
                ]
                delegate: RowLayout {
                    required property var modelData
                    spacing: 24

                    Label {
                        Layout.preferredWidth: theme.textSize * 11
                        text: modelData.keys
                        color: theme.accent
                        font.bold: true
                    }
                    Label { text: modelData.action }
                }
            }
        }
    }
}
