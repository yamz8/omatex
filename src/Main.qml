import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

ApplicationWindow {
    id: win
    width: 960
    height: 680
    // Larger text needs more room for the rows of controls and the help.
    minimumWidth: Math.max(720, looks.implicitWidth + 32, copies.implicitWidth + 200, help.implicitWidth + 32)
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

    // These work from the help popup too, which takes the keyboard from the
    // window; with one window there is none for the wider context to confuse.
    //
    // Closing the last window ends the app, except while it still holds the
    // clipboard, so quitting closes the window rather than calling Qt.quit().
    Shortcut { sequence: "Ctrl+Q"; context: Qt.ApplicationShortcut; onActivated: win.close() }
    Shortcut { sequence: "Ctrl+W"; context: Qt.ApplicationShortcut; onActivated: win.close() }
    Shortcut { sequence: "F1"; context: Qt.ApplicationShortcut; onActivated: help.toggle() }
    Shortcut { sequence: "Ctrl+?"; context: Qt.ApplicationShortcut; onActivated: help.toggle() }
    Shortcut { sequence: "Ctrl+P"; context: Qt.ApplicationShortcut; onActivated: backend.copyPng() }
    Shortcut { sequence: "Ctrl+G"; context: Qt.ApplicationShortcut; onActivated: backend.copySvg() }
    Shortcut { sequence: "Ctrl+Shift+C"; context: Qt.ApplicationShortcut; onActivated: backend.copySource() }
    Shortcut { sequence: "Ctrl+L"; context: Qt.ApplicationShortcut; onActivated: backend.latex = !backend.latex }
    Shortcut { sequence: "Ctrl+I"; context: Qt.ApplicationShortcut; onActivated: backend.color = Qt.colorEqual(backend.color, "black") ? "white" : "black" }
    Shortcut { sequence: "Ctrl+T"; context: Qt.ApplicationShortcut; onActivated: backend.transparent = !backend.transparent }

    Shortcut { sequence: "Alt+Left"; context: Qt.ApplicationShortcut; onActivated: scroller.scroll(-120, 0) }
    Shortcut { sequence: "Alt+Right"; context: Qt.ApplicationShortcut; onActivated: scroller.scroll(120, 0) }
    Shortcut { sequence: "Alt+Up"; context: Qt.ApplicationShortcut; onActivated: scroller.scroll(0, -120) }
    Shortcut { sequence: "Alt+Down"; context: Qt.ApplicationShortcut; onActivated: scroller.scroll(0, 120) }

    Timer { id: copiedTimer; interval: 2500; onTriggered: win.copied = "" }
    Connections {
        target: backend
        function onCopied(what) { win.copied = what; copiedTimer.restart() }
        function onCopyFailed() { win.copied = "failed"; copiedTimer.restart() }
        function onLatexChanged() { win.editor.take() }
    }

    // One editor per language, so each keeps its undo history and cursor.
    readonly property EquationEditor editor: backend.latex ? latexEditor : typstEditor

    component EquationEditor: ScrollView {
        id: view
        required property bool inUse
        required property string hint
        property alias text: area.text
        property alias field: area
        signal edited(string text)
        function take() { area.forceActiveFocus() }

        anchors.fill: parent
        anchors.margins: 2
        visible: inUse
        // A focus scope: without its own focus the editor's never becomes the
        // window's.
        focus: inUse

        TextArea {
            id: area
            objectName: view.inUse ? "editor" : "otherEditor"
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
            // Source shows the characters in it: many coding fonts draw &= as
            // one.
            font.features: { "liga": 0, "calt": 0 }
            wrapMode: TextEdit.Wrap
            textFormat: TextEdit.PlainText
            selectByMouse: true
            Accessible.name: qsTr("Equation")
            onTextChanged: view.edited(text)
            // Last time's equation is carried on from its end.
            Component.onCompleted: cursorPosition = length
            KeyNavigation.priority: KeyNavigation.BeforeItem
            KeyNavigation.tab: hex
            KeyNavigation.backtab: hex

            Label {
                x: 12
                y: 12
                visible: area.length === 0 && area.preeditText === ""
                text: view.hint
                font: area.font
                opacity: 0.4
            }
        }
    }

    component Action: Button {
        id: action
        // One of a set, of which the highlighted one is chosen.
        property bool choice: false
        Accessible.role: choice ? Accessible.RadioButton : Accessible.Button
        Accessible.checkable: choice
        Accessible.checked: choice && highlighted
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
        Accessible.checkable: true
        Accessible.checked: chosen
        Accessible.onPressAction: backend.color = ink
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
                color: backend.previewPaper
                border.color: theme.colors.selection
                clip: true

                Image {
                    anchors.fill: parent
                    anchors.margins: 1
                    visible: backend.previewTransparent
                    source: "qrc:/checker.svg"
                    fillMode: Image.Tile
                }
                // An equation too large to read when it all fits scrolls.
                Flickable {
                    id: scroller
                    objectName: "scroller"
                    anchors.fill: parent
                    contentWidth: Math.max(width, preview.width + 48)
                    contentHeight: Math.max(height, preview.height + 48)
                    boundsBehavior: Flickable.StopAtBounds
                    clip: true
                    // At the end, where the typing usually is, it stays there
                    // as the equation grows.
                    property bool atRight: true
                    property bool atBottom: true
                    function follow() {
                        contentX = atRight ? contentWidth - width : Math.min(contentX, contentWidth - width)
                        contentY = atBottom ? contentHeight - height : Math.min(contentY, contentHeight - height)
                    }
                    function scroll(x, y) {
                        contentX = Math.max(0, Math.min(contentWidth - width, contentX + x))
                        contentY = Math.max(0, Math.min(contentHeight - height, contentY + y))
                        settle()
                    }
                    function settle() {
                        atRight = contentX >= contentWidth - width - 1
                        atBottom = contentY >= contentHeight - height - 1
                    }
                    onMovementEnded: settle()
                    onContentWidthChanged: follow()
                    onContentHeightChanged: follow()
                    onWidthChanged: follow()
                    onHeightChanged: follow()
                    ScrollBar.horizontal: ScrollBar {
                        policy: scroller.contentWidth > scroller.width ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff
                        onPressedChanged: if (!pressed) scroller.settle()
                    }
                    ScrollBar.vertical: ScrollBar {
                        policy: scroller.contentHeight > scroller.height ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff
                        onPressedChanged: if (!pressed) scroller.settle()
                    }

                    // A plain wheel goes along an equation that is only wide.
                    WheelHandler {
                        acceptedDevices: PointerDevice.Mouse
                        enabled: scroller.contentHeight <= scroller.height && scroller.contentWidth > scroller.width
                        onWheel: event => scroller.scroll(-event.angleDelta.y - event.angleDelta.x, 0)
                    }

                    Image {
                        id: preview
                        objectName: "preview"
                        // A comfortable reading size, or down to half of it for an
                        // equation that wouldn't fit.
                        readonly property real fit: Math.max(backend.previewScale / 2,
                                                             Math.min(backend.previewScale,
                                                                      (paper.width - 48) / Math.max(1, implicitWidth),
                                                                      (paper.height - 48) / Math.max(1, implicitHeight)))
                        x: (scroller.contentWidth - width) / 2
                        y: (scroller.contentHeight - height) / 2
                        width: implicitWidth * fit
                        height: implicitHeight * fit
                        source: backend.preview
                        cache: false
                        mipmap: true
                        opacity: backend.error === "" ? 1 : 0.35
                    }
                }
                Label {
                    objectName: "empty"
                    anchors.centerIn: parent
                    width: parent.width - 48
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    visible: backend.preview === "" && backend.error === ""
                    text: qsTr("Type an equation below")
                    color: Qt.colorEqual(backend.previewPaper, "white") ? "#5c5c66" : "#a0a0a8"
                    font.pixelSize: theme.textSize + 6
                }
            }

            RowLayout {
                id: looks
                Layout.fillWidth: true
                spacing: 8

                Action {
                    objectName: "latex"
                    text: "LaTeX"
                    choice: true
                    highlighted: backend.latex
                    onClicked: backend.latex = true
                }
                Action {
                    objectName: "typst"
                    text: "Typst"
                    choice: true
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
                    Layout.preferredHeight: Math.max(40, Math.ceil(contentHeight) + 20)
                    topPadding: 0
                    bottomPadding: 0
                    verticalAlignment: TextInput.AlignVCenter
                    font.family: "monospace"
                    font.pixelSize: win.font.pixelSize
                    maximumLength: 7
                    validator: RegularExpressionValidator { regularExpression: /#?[0-9a-fA-F]{6}/ }
                    Accessible.name: qsTr("Color")
                    color: acceptableInput ? theme.foreground : theme.colors.red
                    // Written only when it says another color, so correcting
                    // one digit doesn't move the cursor.
                    function show() {
                        const typed = (text.startsWith("#") ? text : "#" + text).toLowerCase()
                        if (typed !== backend.color.toString()) text = backend.color.toString()
                    }
                    Component.onCompleted: show()
                    Connections {
                        target: backend
                        function onLookChanged() { hex.show() }
                    }
                    onTextEdited: if (acceptableInput) backend.color = text.startsWith("#") ? text : "#" + text
                    onActiveFocusChanged: activeFocus ? selectAll() : show()
                    // Leaving puts the color back over half a value.
                    Keys.onReturnPressed: win.editor.take()
                    Keys.onEnterPressed: win.editor.take()
                    Keys.onEscapePressed: win.editor.take()
                    KeyNavigation.tab: win.editor.field
                    KeyNavigation.backtab: win.editor.field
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
                border.color: win.editor.activeFocus ? theme.accent : theme.colors.selection
                clip: true

                EquationEditor {
                    id: latexEditor
                    inUse: backend.latex
                    text: backend.latexSource
                    hint: "e^{i\\pi} + 1 = 0"
                    onEdited: text => backend.latexSource = text
                }
                EquationEditor {
                    id: typstEditor
                    inUse: !backend.latex
                    text: backend.typstSource
                    hint: "e^(i pi) + 1 = 0"
                    onEdited: text => backend.typstSource = text
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                // The mark is red rather than the text, which few themes' red
                // leaves readable.
                Rectangle {
                    objectName: "mistake"
                    Layout.preferredWidth: 4
                    Layout.preferredHeight: status.height
                    radius: Math.min(2, theme.radius)
                    color: theme.colors.red
                    visible: win.copied === "failed" || (win.copied === "" && backend.error !== "")
                }
                Label {
                    id: status
                    objectName: "status"
                    Layout.fillWidth: true
                    // Room for two lines always, so an error moves nothing.
                    Layout.preferredHeight: Math.ceil(fontMetrics.height) * 2
                    // Mirroring flips it, so an English error still starts at
                    // the right in Arabic.
                    horizontalAlignment: Text.AlignLeft
                    verticalAlignment: Text.AlignVCenter
                    wrapMode: Text.Wrap
                    maximumLineCount: 2
                    elide: Text.ElideRight
                    textFormat: Text.PlainText
                    text: win.copied === "source" ? qsTr("Copied the source")
                        : win.copied === "svg" ? qsTr("Copied as SVG")
                        : win.copied === "png" ? qsTr("Copied as PNG")
                        : win.copied === "failed" ? qsTr("The equation couldn't be copied")
                        : backend.error !== "" ? backend.error
                        : backend.notice !== "" ? backend.notice
                        : qsTr("F1 shows the shortcuts")
                    FontMetrics { id: fontMetrics; font: win.font }
                    HoverHandler { id: statusHover }
                    ToolTip.visible: truncated && statusHover.hovered
                    ToolTip.text: text
                }
                RowLayout {
                    id: copies
                    spacing: 8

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
    }

    Popup {
        id: help
        objectName: "help"
        function toggle() { opened ? close() : open() }
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        padding: 24
        onClosed: win.editor.take()
        // Material's own veil over a dark window is a bright one.
        Overlay.modal: Rectangle { color: "#80000000" }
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
                    { keys: "Alt+\u2190\u2191\u2193\u2192", action: qsTr("Scroll a large equation") },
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
