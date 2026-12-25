import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

ApplicationWindow {
    id: win
    width: 960
    height: 680
    minimumWidth: 280
    minimumHeight: 260
    visible: true
    title: "Omatex"
    color: theme.background

    Material.theme: theme.light ? Material.Light : Material.Dark
    Material.accent: theme.accent
    Material.background: theme.background
    Material.foreground: theme.foreground
    font.pixelSize: theme.textSize + 2

    readonly property bool rightToLeft: Qt.application.layoutDirection === Qt.RightToLeft
    // A tiling desktop gives a window any size it likes, so the controls take
    // less room, and then more rows, before the equation is crowded out.
    readonly property bool low: height < theme.textSize * 38
    readonly property bool narrow: width < theme.textSize * 38
    readonly property bool tiny: width < theme.textSize * 31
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
            topPadding: win.low ? 6 : 12
            bottomPadding: win.low ? 6 : 12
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
            KeyNavigation.tab: hex.visible ? hex : null
            KeyNavigation.backtab: paperHex.visible ? paperHex : hex.visible ? hex : null

            Label {
                x: 12
                y: area.topPadding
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
        padding: 0
        implicitHeight: Math.ceil(fontMetrics.height) + (win.low ? 12 : 18)
        topInset: 0
        bottomInset: 0
        leftPadding: win.tiny ? 10 : 16
        rightPadding: win.tiny ? 10 : 16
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
        property color current: backend.color
        readonly property bool chosen: Qt.colorEqual(current, ink)
        signal picked()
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
        Accessible.onPressAction: picked()
        MouseArea {
            anchors.fill: parent
            cursorShape: Qt.PointingHandCursor
            onClicked: swatch.picked()
        }
    }

    component HexField: TextField {
        id: hexField
        required property color current
        signal picked(string value)
        // Hex colors read left to right in every language.
        LayoutMirroring.enabled: false
        Layout.preferredWidth: theme.textSize * 8
        Layout.preferredHeight: Math.max(win.low ? 32 : 40, Math.ceil(contentHeight) + (win.low ? 12 : 20))
        topPadding: 0
        bottomPadding: 0
        verticalAlignment: TextInput.AlignVCenter
        font.family: "monospace"
        font.pixelSize: win.font.pixelSize
        maximumLength: 7
        // Three digits are also the start of six, so they wait for Enter.
        readonly property bool whole: /^#?[0-9a-fA-F]{6}$/.test(text)
        readonly property bool brief: /^#?[0-9a-fA-F]{3}$/.test(text)
        validator: RegularExpressionValidator { regularExpression: /#?[0-9a-fA-F]{0,6}/ }
        color: whole || brief ? theme.foreground : theme.colors.red
        // Written only when it says another color, so correcting one digit
        // doesn't move the cursor.
        function show() {
            const typed = (text.startsWith("#") ? text : "#" + text).toLowerCase()
            if (typed !== current.toString()) text = current.toString()
        }
        function leave() {
            if (brief) picked("#" + text.replace("#", "").replace(/./g, "$&$&"))
            win.editor.take()
        }
        Component.onCompleted: show()
        onCurrentChanged: show()
        // The binding above may not have caught up with the text yet.
        onTextEdited: if (/^#?[0-9a-fA-F]{6}$/.test(text)) picked(text.startsWith("#") ? text : "#" + text)
        // Leaving puts the color back over half a value.
        onActiveFocusChanged: activeFocus ? selectAll() : show()
        Keys.onReturnPressed: leave()
        Keys.onEnterPressed: leave()
        Keys.onEscapePressed: win.editor.take()
    }

    Item {
        anchors.fill: parent
        LayoutMirroring.enabled: win.rightToLeft
        LayoutMirroring.childrenInherit: true

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: win.low || win.narrow ? 8 : 16
            spacing: win.low ? 6 : 10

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
                    readonly property int room: win.low ? 16 : 48
                    anchors.fill: parent
                    contentWidth: Math.max(width, preview.width + scroller.room)
                    contentHeight: Math.max(height, preview.height + scroller.room)
                    boundsBehavior: Flickable.StopAtBounds
                    clip: true
                    // What the cursor is at stays in sight, as near as its place in
                    // the source tells: its row, and how far along that it is.
                    function follow() {
                        const text = win.editor.text, at = win.editor.field.cursorPosition
                        const mark = backend.latex ? "\\\\" : "\\\n"
                        const rows = text.split(mark), row = text.slice(0, at).split(mark).length - 1
                        const before = text.slice(0, at).split(mark).pop().length
                        contentX = (contentWidth - width) * Math.min(1, before / Math.max(1, rows[row].replace(/\s+$/, "").length))
                        contentY = (contentHeight - height) * (rows.length > 1 ? row / (rows.length - 1) : at / Math.max(1, text.length))
                    }
                    function scroll(x, y) {
                        contentX = Math.max(0, Math.min(contentWidth - width, contentX + x))
                        contentY = Math.max(0, Math.min(contentHeight - height, contentY + y))
                    }
                    Connections {
                        target: win.editor.field
                        function onCursorPositionChanged() { scroller.follow() }
                    }
                    onContentWidthChanged: follow()
                    onContentHeightChanged: follow()
                    onWidthChanged: follow()
                    onHeightChanged: follow()
                    ScrollBar.horizontal: ScrollBar {
                        policy: scroller.contentWidth > scroller.width ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff
                    }
                    ScrollBar.vertical: ScrollBar {
                        policy: scroller.contentHeight > scroller.height ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff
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
                        // A comfortable reading size, or down to the smallest that
                        // reads for an equation that wouldn't fit.
                        readonly property real fit: Math.max(backend.previewScale * 0.3,
                                                             Math.min(backend.previewScale,
                                                                      (paper.width - scroller.room) / Math.max(1, implicitWidth),
                                                                      (paper.height - scroller.room) / Math.max(1, implicitHeight)))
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

            GridLayout {
                id: looks
                Layout.fillWidth: true
                // The background goes below when it doesn't fit beside.
                columns: languages.implicitWidth + inks.implicitWidth + papers.implicitWidth + 60 > win.width ? 2 : 3
                columnSpacing: win.narrow ? 8 : 16
                rowSpacing: 6

                RowLayout {
                    id: languages
                    spacing: 8
                    Layout.fillWidth: true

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
                }
                RowLayout {
                    id: inks
                    spacing: 8

                    Label { visible: !win.narrow; text: qsTr("Color") }
                    Swatch { objectName: "black"; ink: "#000000"; label: qsTr("Black"); onPicked: backend.color = ink }
                    Swatch { objectName: "white"; ink: "#ffffff"; label: qsTr("White"); onPicked: backend.color = ink }
                    HexField {
                        id: hex
                        objectName: "hex"
                        visible: !win.tiny
                        current: backend.color
                        Accessible.name: qsTr("Color")
                        onPicked: value => backend.color = value
                        KeyNavigation.tab: paperHex.visible ? paperHex : win.editor.field
                        KeyNavigation.backtab: win.editor.field
                    }
                }
                RowLayout {
                    id: papers
                    spacing: 8
                    Layout.columnSpan: looks.columns === 2 ? 2 : 1
                    Layout.alignment: Qt.AlignRight

                    CheckBox {
                        objectName: "transparent"
                        text: qsTr("Transparent")
                        focusPolicy: Qt.NoFocus
                        topPadding: 0
                        bottomPadding: 0
                        font.pixelSize: win.font.pixelSize
                        checked: backend.transparent
                        onToggled: {
                            backend.transparent = checked
                            checked = Qt.binding(() => backend.transparent)
                        }
                    }
                    Swatch {
                        objectName: "blackFill"
                        visible: !backend.transparent
                        ink: "#000000"
                        current: backend.fill
                        label: qsTr("Black background")
                        onPicked: backend.fill = ink
                    }
                    Swatch {
                        objectName: "whiteFill"
                        visible: !backend.transparent
                        ink: "#ffffff"
                        current: backend.fill
                        label: qsTr("White background")
                        onPicked: backend.fill = ink
                    }
                    HexField {
                        id: paperHex
                        objectName: "fillHex"
                        visible: !backend.transparent && !win.tiny
                        current: backend.fill
                        Accessible.name: qsTr("Background color")
                        onPicked: value => backend.fill = value
                        KeyNavigation.tab: win.editor.field
                        KeyNavigation.backtab: hex
                    }
                }
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: Math.round(win.low ? Math.max(theme.textSize * 5, win.height * 0.2) : Math.max(110, win.height * 0.22))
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

            GridLayout {
                Layout.fillWidth: true
                columns: win.narrow ? 2 : 3
                columnSpacing: 8
                rowSpacing: 6

                // The mark is red rather than the text, which few themes' red
                // leaves readable.
                Rectangle {
                    objectName: "mistake"
                    Layout.preferredWidth: 4
                    Layout.preferredHeight: status.height
                    radius: Math.min(2, theme.radius)
                    color: win.copied === "failed" || backend.error !== "" ? theme.colors.red : theme.colors.yellow || theme.accent
                    visible: win.copied === "failed" || (win.copied === "" && (backend.error !== "" || backend.notice !== ""))
                }
                Label {
                    id: status
                    objectName: "status"
                    Layout.fillWidth: true
                    // In a small window the hint isn't worth a row.
                    visible: !win.narrow || win.copied !== "" || backend.error !== "" || backend.notice !== ""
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
                    Layout.columnSpan: win.narrow ? 2 : 1
                    Layout.fillWidth: win.narrow

                    Item { visible: win.narrow; Layout.fillWidth: true }
                    Action {
                        objectName: "copySource"
                        text: qsTr("Copy source")
                        enabled: backend.source.trim() !== ""
                        onClicked: backend.copySource()
                    }
                    Action {
                        objectName: "copySvg"
                        text: win.tiny ? "SVG" : qsTr("Copy SVG")
                        Accessible.name: qsTr("Copy SVG")
                        enabled: backend.canCopy
                        onClicked: backend.copySvg()
                    }
                    Action {
                        objectName: "copyPng"
                        text: win.tiny ? "PNG" : qsTr("Copy PNG")
                        Accessible.name: qsTr("Copy PNG")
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
        padding: win.low || win.narrow ? 12 : 24
        width: Math.min(implicitWidth, win.width - 16)
        height: Math.min(implicitHeight, win.height - 16)
        onClosed: win.editor.take()
        // Material's own veil over a dark window is a bright one.
        Overlay.modal: Rectangle { color: "#80000000" }
        background: Rectangle {
            color: theme.background
            border.color: theme.colors.selection
            radius: theme.radius
        }

        contentItem: Flickable {
            implicitWidth: shortcuts.implicitWidth
            implicitHeight: shortcuts.implicitHeight
            contentWidth: shortcuts.implicitWidth
            contentHeight: shortcuts.implicitHeight
            boundsBehavior: Flickable.StopAtBounds
            clip: true

            ColumnLayout {
                id: shortcuts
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
}
