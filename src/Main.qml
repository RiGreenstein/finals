import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

ApplicationWindow {
    id: win
    width: 1120
    height: 760
    minimumWidth: 760
    minimumHeight: 520
    visible: true
    title: "Finals"
    color: theme.background
    Material.theme: theme.dark ? Material.Dark : Material.Light
    Material.accent: theme.accent
    Material.foreground: theme.foreground
    Material.roundedScale: win.round

    readonly property int round: 8
    // Text a step clearer than the theme's, and lines a step quieter, so that type does the work of boxes.
    readonly property color ink: theme.dark ? Qt.tint(theme.foreground, "#8cffffff") : Qt.tint(theme.foreground, "#73000000")
    readonly property color hair: Qt.alpha(theme.foreground, .11)
    readonly property color fill: Qt.alpha(theme.foreground, .075)
    readonly property bool signedIn: !!backend.config.user
    property string selectedId
    readonly property var course: backend.courses.find(c => c.id === selectedId) ?? backend.courses[0] ?? null
    readonly property bool dialogOpen: signIn.visible || settings.visible || choose.visible || gpaPanel.visible || pastPanel.visible || newProfile.visible || dropProfile.visible || help.visible
    property var plan: ({})
    property var replaced: ({}) // Assignment id to points
    property var added: []
    property int tab: 0
    property string page: "home" // home, compare, or course
    readonly property bool overview: page === "home"
    property var past: []
    readonly property var series: {
        // Checked for color blindness on these backgrounds. Colors stay with the class.
        const colors = theme.dark ? ["#338ced", "#e76624", "#00a888", "#d28e05", "#e24d8b", "#0aac23", "#9887ef", "#eb6263"] : ["#257de0", "#f47230", "#00b894", "#f2a600", "#ee7fac", "#008a17", "#6a4ce2", "#ec4647"]
        if (page !== "compare") return []
        const all = backend.courses.map((c, i) => ({name: c.title, color: colors[i] ?? theme.secondary, points: backend.history(c)})).filter(x => x.points.length > 1)
        const dates = [].concat(...all.map(x => x.points.map(p => p.date))).sort()
        // Every class spans the same dates, holding its grade before its first and after its last score, so no line stops short.
        return all.map(x => ({name: x.name, color: x.color, points: [{date: dates[0], percent: x.points[0].percent}].concat(x.points, {date: dates[dates.length - 1], percent: x.points[x.points.length - 1].percent})}))
    }
    readonly property var lone: page === "course" && tab === 2 && course ? [{name: course.title, color: String(theme.accent), points: backend.history(course)}].filter(x => x.points.length > 1) : []
    property bool studyFirst
    property var pretend: ({}) // Course id to a letter to try
    property var rows: []
    function reloadRows() { rows = backend.overview(); past = backend.semesters() }
    onPageChanged: reloadRows()
    readonly property var sorted: studyFirst ? rows.slice().sort((a, b) => rank(b) - rank(a)) : rows
    // Where studying can still win a letter, by how much the final moves the grade.
    function rank(r) { const s = r.study; return s.letter && s.need > 0 && !r.guess ? s.swing : s.letter && s.need > 0 ? s.swing / 1000 : -1 }
    function gpa(weighted) { return backend.gpa(rows.map(r => ({letter: pretend[r.course.id] ?? r.letter, level: r.level})), weighted, !!backend.config.plusMinus) }
    function advice(r) {
        if (r.final.graded) return qsTr("Final is in")
        const s = r.study
        if (!s.letter) return s.swing ? qsTr("Letter is set") : qsTr("No grade yet")
        if (s.need <= 0) return qsTr("%1 locked in").arg(s.letter)
        return qsTr("%1 for %2").arg(pct(Math.ceil(s.need * 10) / 10)).arg(/^[AF]/.test(s.letter) ? qsTr("an %1").arg(s.letter) : qsTr("a %1").arg(s.letter)) + (r.guess ? qsTr(" if it's worth 20%") : qsTr(" on the final"))
    }
    readonly property string courseId: course ? course.id : ""
    readonly property var standing: rows.find(r => r.course.id === courseId)?.standing ?? ({})
    onCourseIdChanged: { plan = course ? backend.plan(course) : ({}); replaced = ({}); added = [] }

    function pct(v) { return v === undefined || v === null ? "–" : (Math.round(v * 100) / 100).toLocaleString(Qt.locale(), "f", 2).replace(/[.,]?0+$/, "") + "%" }
    function brief(v) { return v === undefined || v === null ? "–" : v.toLocaleString(Qt.locale(), "f", 1) }
    function num(text) { const s = text.trim().replace(",", "."); return s !== "" && isFinite(s) ? Number(s) : NaN }
    function change(key, value) { const p = Object.assign({}, plan); p[key] = value; plan = p; backend.setPlan(courseId, p) }
    function step(n) { if (page !== "course") { page = "course"; return } const i = backend.courses.findIndex(c => c.id === courseId); if (i + n >= 0 && i + n < backend.courses.length) selectedId = backend.courses[i + n].id }
    // The answer for one target, in words that say when it is settled.
    function verdict(v) {
        if (v === null || v === undefined) return {text: qsTr("–"), color: theme.secondary}
        if (v <= 0) return {text: qsTr("Safe"), color: theme.green}
        return {text: pct(Math.ceil(v * 100 - 1e-6) / 100), color: v > 100 ? theme.red : win.ink}
    }
    // Ungraded first, as those are what can still change.
    readonly property var ordered: (course?.assignments ?? []).slice().sort((a, b) => (b.counts && b.possible > 0 && !b.points) - (a.counts && a.possible > 0 && !a.points))
    readonly property var finalExam: course ? backend.finalOf(course, plan) : ({ids: [], names: "", possible: 0, graded: false})
    readonly property bool listed: finalExam.ids.length > 0
    readonly property real finalPoints: listed ? finalExam.possible : plan.byPoints ? plan.worth ?? 0 : 0
    // The same in points, rounded up to what reaches the grade.
    function inPoints(need) { return need > 0 && finalPoints > 0 ? Math.ceil(need * finalPoints / 10 - 1e-6) / 10 + " / " + finalPoints : "" }
    // Every semester, this one included once it is one.
    function cumulative(weighted) {
        let sum = 0, count = 0
        for (const p of past) { sum += (weighted ? p.weighted : p.gpa) * p.count; count += p.count }
        const now = backend.semester ? gpa(weighted) : null
        if (now !== null) { const n = rows.filter(r => r.level !== 2 && (pretend[r.course.id] ?? r.letter)).length; sum += now * n; count += n }
        return count ? sum / count : null
    }
    readonly property var likely: course ? backend.likely(course, listed ? course.assignments.find(a => a.id === finalExam.ids[0])?.category ?? "" : plan.category ?? "") : ({})
    function odds(need) {
        if (need === null || need <= 0 || !likely.count) return ""
        return need > 100 ? qsTr("Out of reach without extra credit") : need <= likely.low ? qsTr("Below your usual range") : need <= likely.high ? qsTr("Within your usual range") : qsTr("Above your usual range")
    }
    readonly property var whatIf: course ? backend.projected(course, Object.keys(replaced).map(id => ({id: id, points: replaced[id]})), added) : null

    onActiveChanged: if (active) backend.reload()
    Component.onCompleted: { reloadRows(); if (signedIn) backend.refresh(); else signIn.open() }
    Timer { interval: 60000; running: true; repeat: true; onTriggered: backend.reload() } // The timer may have found news

    component Key: Shortcut { context: Qt.ApplicationShortcut; enabled: !win.dialogOpen }
    Key { sequences: ["?", "Shift+?", "F1"]; onActivated: help.open() }
    Key { sequences: ["Q", "Ctrl+Q"]; onActivated: win.close() }
    Key { sequences: ["R", "F5"]; onActivated: if (win.signedIn) backend.refresh() }
    Key { sequences: ["Up", "K"]; onActivated: win.step(-1) }
    Key { sequences: ["Down", "J"]; onActivated: win.step(1) }
    Key { sequence: "1"; onActivated: { win.page = "course"; win.tab = 0 } }
    Key { sequence: "2"; onActivated: { win.page = "course"; win.tab = 1 } }
    Key { sequence: "3"; onActivated: { win.page = "course"; win.tab = 2 } }
    Key { sequence: "O"; onActivated: win.page = "home" }
    Key { sequence: "C"; onActivated: win.page = "compare" }
    Key { sequence: "P"; onActivated: { const all = backend.profiles; if (all.length > 1) backend.switchTo(all[(all.findIndex(p => p.id === backend.profile) + 1) % all.length].id) } }
    Connections {
        target: backend
        function onSwitched() { // Classes may share ids with the last profile's
            win.selectedId = ""; win.page = "home"; win.tab = 0; win.replaced = ({}); win.added = []; win.pretend = ({})
            win.plan = win.course ? backend.plan(win.course) : ({})
            win.reloadRows()
            if (!win.signedIn) signIn.open()
        }
    }
    Key { sequences: ["S", "Ctrl+,"]; onActivated: settings.open() }

    component Txt: Label { color: win.ink; font.pixelSize: 14 }
    component Dim: Label { color: theme.secondary; font.pixelSize: 13 }
    component Title: Txt { font.pixelSize: 30; font.weight: Font.Bold; font.letterSpacing: -.6; textFormat: Text.PlainText }
    // A number that lines up with the ones above it.
    component Figure: Txt { font.features: { "tnum": 1 } }
    component Btn: Button {
        id: btn
        property bool primary
        implicitHeight: 32
        implicitWidth: Math.max(72, implicitContentWidth + 28)
        topInset: 0; bottomInset: 0
        leftPadding: 14; rightPadding: 14
        contentItem: Label { text: btn.text; color: btn.primary ? theme.accentForeground : win.ink; opacity: btn.enabled ? 1 : .4; font.pixelSize: 13; font.weight: Font.Medium; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
        background: Rectangle { radius: win.round; color: btn.primary ? theme.accent : win.fill; opacity: !btn.enabled ? .5 : btn.down ? .7 : btn.hovered ? .88 : 1; border.width: btn.visualFocus ? 2 : 0; border.color: btn.primary ? win.ink : theme.accent }
    }
    component Field: TextField {
        id: field
        property string name: placeholderText
        property bool bad
        implicitHeight: 32
        topPadding: 5; bottomPadding: 5; leftPadding: 10; rightPadding: 10
        color: win.ink
        font.pixelSize: 14
        font.features: { "tnum": 1 }
        placeholderTextColor: activeFocus || text ? "transparent" : theme.secondary // Material floats it into the edge
        selectByMouse: true
        Accessible.name: name
        // Escape gives the keys back to the window.
        Keys.onEscapePressed: event => { if (win.dialogOpen) event.accepted = false; else body.forceActiveFocus() }
        background: Rectangle { radius: win.round - 1; color: win.fill; border.width: field.activeFocus || field.bad ? 2 : 0; border.color: field.bad ? theme.red : theme.accent }
    }
    // Blank is 0. What is being typed is left alone, so "9." or nothing at all stays as it is.
    component NumField: Field {
        id: numField
        property real value
        property real most: 100000
        readonly property real typed: text.trim() === "" ? 0 : win.num(text)
        signal edited(real v)
        Layout.preferredWidth: 76
        bad: !(typed >= 0 && typed <= most)
        function show() { if (!activeFocus) text = value ? Math.round(value * 100) / 100 : "" }
        onValueChanged: show()
        onActiveFocusChanged: show()
        Component.onCompleted: show()
        onTextEdited: { const v = text.trim() === "" ? 0 : win.num(text); if (v >= 0 && v <= most) edited(v) }
    }
    component Pick: ComboBox {
        id: pick
        implicitHeight: 32
        topInset: 0; bottomInset: 0
        Layout.preferredWidth: 200
        contentItem: Label { text: pick.displayText; textFormat: Text.PlainText; color: win.ink; font.pixelSize: 14; leftPadding: 10; verticalAlignment: Text.AlignVCenter; elide: Text.ElideRight }
        indicator: Label { x: pick.width - width - 10; anchors.verticalCenter: parent.verticalCenter; text: "⌄"; color: theme.secondary; font.pixelSize: 14 }
        background: Rectangle { radius: win.round - 1; color: win.fill; border.width: pick.visualFocus ? 2 : 0; border.color: theme.accent }
        delegate: ItemDelegate {
            id: option
            required property string modelData
            required property int index
            width: ListView.view.width
            implicitHeight: 32
            topInset: 0; bottomInset: 0
            highlighted: pick.highlightedIndex === index
            contentItem: Label { text: option.modelData; textFormat: Text.PlainText; color: option.highlighted ? theme.accentForeground : win.ink; font.pixelSize: 14; verticalAlignment: Text.AlignVCenter; elide: Text.ElideRight }
            background: Rectangle { radius: 5; color: option.highlighted ? theme.accent : "transparent" }
        }
        popup: Popup {
            y: pick.height + 4
            width: Math.max(pick.width, 120)
            padding: 5
            implicitHeight: Math.min(contentItem.implicitHeight + 10, 320)
            contentItem: ListView { clip: true; implicitHeight: contentHeight; model: pick.popup.visible ? pick.delegateModel : null; currentIndex: pick.highlightedIndex; ScrollBar.vertical: ScrollBar {} }
            background: Rectangle { radius: 9; color: theme.raised; border.color: win.hair }
        }
    }
    component Toggle: Switch {
        id: toggle
        implicitHeight: 40
        padding: 0
        indicator: Rectangle {
            x: toggle.width - width
            anchors.verticalCenter: parent.verticalCenter
            implicitWidth: 40; implicitHeight: 24; radius: 12
            color: toggle.checked ? theme.green : Qt.alpha(theme.foreground, .2)
            border.width: toggle.visualFocus ? 2 : 0; border.color: theme.accent
            Behavior on color { ColorAnimation { duration: 150 } }
            Rectangle { x: toggle.checked ? 18 : 2; y: 2; width: 20; height: 20; radius: 10; color: "white"; Behavior on x { NumberAnimation { duration: 150; easing.type: Easing.OutCubic } } }
        }
        contentItem: Txt { text: toggle.text; rightPadding: 52; verticalAlignment: Text.AlignVCenter; elide: Text.ElideRight }
        background: null
    }
    component Panel: Dialog {
        id: panel
        modal: true
        anchors.centerIn: Overlay.overlay
        width: Math.min(460, win.width - 40)
        padding: 24
        topPadding: 12
        background: Rectangle { color: theme.panel; radius: 14; border.color: win.hair }
        Overlay.modal: Rectangle { color: "#73000000" }
        header: Txt { text: panel.title; font.pixelSize: 20; font.weight: Font.Bold; font.letterSpacing: -.3; leftPadding: 24; topPadding: 22 }
        enter: Transition { NumberAnimation { property: "opacity"; from: 0; to: 1; duration: 140 } NumberAnimation { property: "scale"; from: .97; to: 1; duration: 180; easing.type: Easing.OutCubic } }
        exit: Transition { NumberAnimation { property: "opacity"; to: 0; duration: 100 } }
        onClosed: body.forceActiveFocus()
    }
    // Rows that belong together, with a line between them.
    component Group: Rectangle {
        id: group
        default property alias content: groupRows.data
        Layout.fillWidth: true
        implicitHeight: groupRows.implicitHeight
        radius: 12
        color: theme.panel
        ColumnLayout { id: groupRows; width: parent.width; spacing: 0 }
    }
    component Cell: Item {
        id: cell
        default property alias content: cellRow.data
        property bool first
        Layout.fillWidth: true
        implicitHeight: Math.max(48, cellRow.implicitHeight + 20)
        Rectangle { visible: !cell.first; x: 18; width: parent.width - 18; height: 1; color: win.hair }
        RowLayout { id: cellRow; anchors { fill: parent; leftMargin: 18; rightMargin: 14 } spacing: 12 }
    }
    component Caption: Dim { leftPadding: 18; rightPadding: 18; wrapMode: Text.Wrap; Layout.fillWidth: true; font.pixelSize: 12 }
    component Head: Txt { font.pixelSize: 17; font.weight: Font.DemiBold; font.letterSpacing: -.2; leftPadding: 2 }
    // A button that is only its text.
    component Flat: Button {
        id: flat
        implicitHeight: 32
        topInset: 0; bottomInset: 0
        leftPadding: 8; rightPadding: 8
        contentItem: Label { text: flat.text; color: theme.accent; opacity: !flat.enabled ? .4 : flat.down ? .6 : flat.hovered ? .8 : 1; font.pixelSize: 13; font.weight: Font.Medium; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
        background: Rectangle { radius: 6; color: "transparent"; border.width: flat.visualFocus ? 2 : 0; border.color: theme.accent }
    }
    // One of a few views, as a segmented control.
    component Segments: Rectangle {
        id: segments
        property var names: []
        implicitWidth: 330
        implicitHeight: 32
        radius: win.round
        color: win.fill
        Rectangle {
            x: 2 + win.tab * (segments.width - 4) / segments.names.length; y: 2
            width: (segments.width - 4) / segments.names.length; height: parent.height - 4
            radius: win.round - 2
            color: theme.dark ? Qt.tint(theme.raised, Qt.alpha(theme.foreground, .2)) : "white"
            Behavior on x { NumberAnimation { duration: 180; easing.type: Easing.OutCubic } }
        }
        Row {
            anchors { fill: parent; margins: 2 }
            Repeater {
                model: segments.names
                AbstractButton {
                    id: segment
                    required property string modelData
                    required property int index
                    width: parent.width / segments.names.length; height: parent.height
                    Accessible.name: modelData
                    Accessible.role: Accessible.RadioButton
                    onClicked: { win.tab = index; body.forceActiveFocus() }
                    contentItem: Label { text: segment.modelData; color: win.ink; opacity: win.tab === segment.index || segment.hovered ? 1 : .75; font.pixelSize: 13; font.weight: win.tab === segment.index ? Font.DemiBold : Font.Normal; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
                    background: Rectangle { color: "transparent"; radius: win.round - 2; border.width: segment.visualFocus ? 2 : 0; border.color: theme.accent }
                }
            }
        }
    }
    // Grades over time. With several lines the list below names them, and follows the pointer.
    component Lines: ColumnLayout {
        id: lines
        property var series: []
        property var at: null // Time under the pointer
        property int picked: -1
        spacing: 14
        onSeriesChanged: { at = null; picked = -1; canvas.requestPaint() }
        onAtChanged: canvas.requestPaint()
        onPickedChanged: canvas.requestPaint()
        function time(p) { return new Date(p.date + "T12:00").getTime() }
        function valueAt(x) { let v = null; for (const p of x.points) if (at === null || time(p) <= at) v = p.percent; return v }
        readonly property var values: [].concat(...series.map(x => x.points.map(p => p.percent)))
        readonly property var times: [].concat(...series.map(x => x.points.map(time)))
        readonly property real low: Math.max(0, Math.floor((Math.min(...values) - 2) / 5) * 5)
        readonly property real high: Math.ceil((Math.max(...values) + 1) / 5) * 5
        readonly property real first: Math.min(...times)
        readonly property real last: Math.max(...times)
        Group {
            implicitHeight: 340
            Canvas {
                id: canvas
                width: parent.width - 36; height: 304; Layout.margins: 18; Layout.fillWidth: true; Layout.preferredHeight: 304
                Accessible.role: Accessible.Graphic
                Accessible.name: lines.series.map(x => x.name + " " + win.pct(x.points[x.points.length - 1].percent)).join(", ")
                function px(t) { return 44 + (t - lines.first) / Math.max(1, lines.last - lines.first) * (width - 56) }
                function py(v) { return 8 + (lines.high - v) / Math.max(1, lines.high - lines.low) * (height - 38) }
                onWidthChanged: requestPaint()
                Connections { target: theme; function onChanged() { canvas.requestPaint() } }
                onPaint: {
                    const c = getContext("2d")
                    c.reset()
                    if (!lines.series.length) return
                    c.font = "12px sans-serif"; c.lineJoin = "round"; c.lineCap = "round"
                    const span = lines.high - lines.low, step = span > 40 ? 20 : span > 15 ? 10 : 5
                    for (let v = Math.ceil(lines.low / step) * step; v <= lines.high; v += step) {
                        c.strokeStyle = win.hair; c.fillStyle = theme.secondary; c.lineWidth = 1
                        c.beginPath(); c.moveTo(44, py(v)); c.lineTo(width - 12, py(v)); c.stroke()
                        c.fillText(v + "%", 2, py(v) + 4)
                    }
                    c.fillStyle = theme.secondary
                    c.fillText(new Date(lines.first).toLocaleDateString(Qt.locale(), Locale.ShortFormat), 44, height - 4)
                    c.textAlign = "right"
                    c.fillText(new Date(lines.last).toLocaleDateString(Qt.locale(), Locale.ShortFormat), width - 12, height - 4)
                    if (lines.at !== null) {
                        c.strokeStyle = theme.secondary; c.lineWidth = 1
                        c.beginPath(); c.moveTo(px(lines.at), 4); c.lineTo(px(lines.at), height - 24); c.stroke()
                    }
                    lines.series.forEach((x, i) => {
                        c.globalAlpha = lines.picked >= 0 && lines.picked !== i ? .18 : 1
                        c.strokeStyle = x.color; c.lineWidth = lines.picked === i ? 3 : 2
                        c.beginPath()
                        x.points.forEach((p, k) => k ? c.lineTo(px(lines.time(p)), py(p.percent)) : c.moveTo(px(lines.time(p)), py(p.percent)))
                        c.stroke()
                        // Where the line is at the pointer, else its end.
                        let dot = x.points[x.points.length - 1]
                        if (lines.at !== null) for (const p of x.points) if (lines.time(p) <= lines.at) dot = p
                        if (lines.at !== null && lines.time(dot) > lines.at) return
                        c.beginPath(); c.arc(px(lines.time(dot)), py(dot.percent), 6, 0, 7); c.fillStyle = theme.panel; c.fill()
                        c.beginPath(); c.arc(px(lines.time(dot)), py(dot.percent), 4, 0, 7); c.fillStyle = x.color; c.fill()
                    })
                    c.globalAlpha = 1
                }
                HoverHandler {
                    onPointChanged: {
                        if (!hovered || !lines.times.length) { lines.at = null; return }
                        let best = lines.times[0]
                        for (const t of lines.times) if (Math.abs(canvas.px(t) - point.position.x) < Math.abs(canvas.px(best) - point.position.x)) best = t
                        lines.at = best
                    }
                }
            }
        }
        Dim { text: lines.at !== null ? new Date(lines.at).toLocaleDateString(Qt.locale(), Locale.LongFormat) : qsTr("Now") }
        Group {
            Repeater {
                model: lines.series
                Cell {
                    id: key
                    required property var modelData
                    required property int index
                    first: index === 0
                    implicitHeight: 42
                    HoverHandler { onHoveredChanged: lines.picked = hovered && lines.series.length > 1 ? key.index : -1 }
                    Rectangle { implicitWidth: 9; implicitHeight: 9; radius: 5; color: key.modelData.color }
                    Txt { text: key.modelData.name; textFormat: Text.PlainText; elide: Text.ElideRight; Layout.fillWidth: true }
                    Figure { text: win.pct(lines.valueAt(key.modelData)); color: theme.secondary }
                }
            }
        }
    }
    component Page: ScrollView {
        id: page
        default property alias content: column.data
        property string name
        visible: !!win.course && win.page === name
        anchors { left: side.right; right: parent.right; top: parent.top; bottom: parent.bottom }
        contentWidth: availableWidth
        contentHeight: column.implicitHeight + 72
        opacity: visible ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: 180; easing.type: Easing.OutCubic } }
        ColumnLayout {
            id: column
            width: Math.min(720, page.availableWidth - 72)
            x: (page.availableWidth - width) / 2
            y: 36
            spacing: 20
        }
    }
    component Nav: AbstractButton {
        id: nav
        property bool current
        property var percent
        property bool graded: true
        width: ListView.view ? ListView.view.width : implicitWidth
        implicitHeight: 34
        Accessible.name: graded ? text + ", " + win.pct(percent) : text
        background: Rectangle { radius: 7; color: nav.current ? theme.accent : nav.hovered ? win.fill : "transparent"; border.width: nav.visualFocus ? 2 : 0; border.color: win.ink }
        contentItem: RowLayout {
            spacing: 10
            Txt { Layout.leftMargin: 10; text: nav.text; textFormat: Text.PlainText; color: nav.current ? theme.accentForeground : win.ink; font.pixelSize: 13; font.weight: nav.current ? Font.Medium : Font.Normal; elide: Text.ElideRight; Layout.fillWidth: true }
            Figure { visible: nav.graded; Layout.rightMargin: 10; text: win.brief(nav.percent); color: nav.current ? theme.accentForeground : theme.secondary; font.pixelSize: 13 }
        }
    }
    component Problem: Label { visible: text !== ""; color: theme.red; wrapMode: Text.Wrap; Layout.fillWidth: true; font.pixelSize: 13; Accessible.role: Accessible.AlertMessage; Accessible.name: text }

    Item {
        id: body
        anchors.fill: parent
        focus: true

        Rectangle {
            id: side
            width: 240
            height: parent.height
            color: theme.panel
            ColumnLayout {
                anchors { fill: parent; margins: 12; topMargin: 18 }
                spacing: 2
                Pick {
                    id: who
                    readonly property int at: backend.profiles.findIndex(p => p.id === backend.profile)
                    Layout.fillWidth: true
                    Layout.bottomMargin: 10
                    Accessible.name: qsTr("Profile")
                    model: backend.profiles.map(p => p.name).concat([qsTr("Add Profile…")])
                    currentIndex: at
                    onModelChanged: currentIndex = Qt.binding(() => at) // A new list resets it
                    onActivated: i => {
                        currentIndex = Qt.binding(() => at)
                        body.forceActiveFocus()
                        if (i === backend.profiles.length) newProfile.open()
                        else if (i !== at) backend.switchTo(backend.profiles[i].id)
                    }
                }
                Nav { visible: backend.courses.length > 0; Layout.fillWidth: true; text: qsTr("Home"); graded: false; current: win.page === "home"; onClicked: { win.page = "home"; body.forceActiveFocus() } }
                Nav { visible: backend.courses.length > 0; Layout.fillWidth: true; text: qsTr("Compare"); graded: false; current: win.page === "compare"; onClicked: { win.page = "compare"; body.forceActiveFocus() } }
                Dim { visible: backend.courses.length > 0; text: backend.period; textFormat: Text.PlainText; leftPadding: 10; topPadding: 18; bottomPadding: 4; font.pixelSize: 11; font.weight: Font.DemiBold }
                ListView {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    spacing: 2
                    model: backend.courses
                    delegate: Nav {
                        required property var modelData
                        text: modelData.title
                        percent: modelData.percent
                        current: win.page === "course" && modelData.id === win.courseId
                        onClicked: { win.selectedId = modelData.id; win.page = "course"; body.forceActiveFocus() }
                    }
                }
                Problem { text: backend.problem; leftPadding: 10 }
                Dim { leftPadding: 10; font.pixelSize: 11; text: backend.busy ? qsTr("Checking…") : backend.checked ? qsTr("Updated %1").arg(new Date(backend.checked).toLocaleTimeString(Qt.locale(), Locale.ShortFormat)) : "" }
                RowLayout {
                    Layout.leftMargin: 2
                    spacing: 4
                    Flat { text: qsTr("Refresh"); visible: win.signedIn; enabled: !backend.busy; onClicked: backend.refresh() }
                    Flat { text: qsTr("Settings"); visible: win.signedIn || backend.profiles.length > 1; onClicked: settings.open() }
                    Btn { text: qsTr("Sign In"); visible: !win.signedIn; primary: true; onClicked: signIn.open(); Layout.fillWidth: true }
                }
            }
        }

        Txt {
            anchors { left: side.right; right: parent.right; verticalCenter: parent.verticalCenter; margins: 40 }
            visible: !win.course
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            color: theme.secondary
            text: !win.signedIn ? qsTr("Sign in to see your grades") : backend.busy ? qsTr("Getting your grades…") : qsTr("No classes yet.")
        }

        Page {
            name: "home"
            Title { text: backend.semester ? qsTr("%1 Semester").arg(backend.period) : backend.period || qsTr("Grades") }
            Group {
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 0
                    Repeater {
                        model: [qsTr("GPA"), qsTr("Weighted GPA"), qsTr("All Semesters")]
                        AbstractButton {
                            id: stat
                            required property string modelData
                            required property int index
                            readonly property var v: !win.rows.length ? null : index === 2 ? win.cumulative(false) : win.gpa(index === 1)
                            Layout.fillWidth: true
                            Layout.preferredWidth: 1
                            implicitHeight: 92
                            Accessible.name: modelData + " " + (v === null ? "" : v.toFixed(2))
                            onClicked: index === 2 ? pastPanel.open() : gpaPanel.open()
                            background: Rectangle { radius: 12; color: stat.hovered ? win.fill : "transparent"; border.width: stat.visualFocus ? 2 : 0; border.color: theme.accent
                                Rectangle { visible: stat.index > 0; width: 1; height: parent.height - 36; y: 18; color: win.hair } }
                            contentItem: ColumnLayout {
                                spacing: 2
                                Item { Layout.fillHeight: true }
                                Figure { Layout.leftMargin: 18; text: stat.v === null ? "–" : stat.v.toFixed(2); font.pixelSize: 28; font.weight: Font.DemiBold; font.letterSpacing: -.5 }
                                Dim { Layout.leftMargin: 18; text: stat.modelData; elide: Text.ElideRight; Layout.fillWidth: true }
                                Item { Layout.fillHeight: true }
                            }
                        }
                    }
                }
            }
            RowLayout {
                Layout.topMargin: 8
                Head { text: win.studyFirst ? qsTr("Study First") : qsTr("Classes"); Layout.fillWidth: true }
                Flat { text: win.studyFirst ? qsTr("Show in Class Order") : qsTr("Sort by What to Study"); onClicked: win.studyFirst = !win.studyFirst }
            }
            Group {
                Layout.topMargin: -10
                Repeater {
                    model: win.sorted
                    AbstractButton {
                        id: entry
                        required property var modelData
                        required property int index
                        Layout.fillWidth: true
                        implicitHeight: 64
                        Accessible.name: modelData.course.title + ", " + win.pct(modelData.course.percent) + ", " + win.advice(modelData)
                        onClicked: { win.selectedId = modelData.course.id; win.tab = 0; win.page = "course"; body.forceActiveFocus() }
                        background: Rectangle { radius: 12; color: entry.hovered ? win.fill : "transparent"; border.width: entry.visualFocus ? 2 : 0; border.color: theme.accent
                            Rectangle { visible: entry.index > 0; x: 18; width: parent.width - 18; height: 1; color: win.hair } }
                        contentItem: RowLayout {
                            spacing: 12
                            ColumnLayout {
                                Layout.leftMargin: 18
                                spacing: 2
                                Txt { text: entry.modelData.course.title; textFormat: Text.PlainText; font.pixelSize: 15; font.weight: Font.Medium; elide: Text.ElideRight; Layout.fillWidth: true }
                                Dim { text: win.advice(entry.modelData); elide: Text.ElideRight; Layout.fillWidth: true }
                            }
                            ColumnLayout {
                                spacing: 0
                                Figure { Layout.alignment: Qt.AlignRight; text: entry.modelData.course.percent === undefined ? "–" : win.brief(entry.modelData.course.percent) + "%"; font.pixelSize: 17; font.weight: Font.Medium }
                                Dim { Layout.alignment: Qt.AlignRight; visible: entry.modelData.standing.top !== undefined; text: qsTr("Top %1%").arg(entry.modelData.standing.top); font.pixelSize: 12 }
                            }
                            Dim { Layout.preferredWidth: 22; text: entry.modelData.letter; textFormat: Text.PlainText; font.pixelSize: 15 }
                            Dim { Layout.rightMargin: 16; text: "›"; font.pixelSize: 20; opacity: .6 }
                        }
                    }
                }
            }
        }

        Page {
            name: "compare"
            Title { text: qsTr("Compare") }
            Lines { visible: win.series.length > 0; series: win.series; Layout.fillWidth: true }
            Caption { text: win.series.length ? qsTr("Estimated from scores and due dates") : qsTr("Not enough graded work yet") }
        }

        Page {
                name: "course"
                RowLayout {
                    spacing: 20
                    ColumnLayout {
                        spacing: 2
                        Title { text: win.course?.title ?? ""; elide: Text.ElideRight; Layout.fillWidth: true }
                        Dim { text: win.course?.teacher ?? ""; textFormat: Text.PlainText; font.pixelSize: 15; elide: Text.ElideRight; Layout.fillWidth: true }
                    }
                    ColumnLayout {
                        spacing: 2
                        Figure { Layout.alignment: Qt.AlignRight; text: win.pct(win.course?.percent); font.pixelSize: 30; font.weight: Font.Bold; font.letterSpacing: -.6 }
                        Dim { Layout.alignment: Qt.AlignRight; text: win.course?.letter ?? ""; textFormat: Text.PlainText; font.pixelSize: 15 }
                    }
                }
                // Where the grade stands in the class: each letter's share, with this one's own in the accent.
                ColumnLayout {
                    id: classRank
                    visible: win.standing.shares !== undefined
                    Layout.fillWidth: true
                    spacing: 6
                    Accessible.role: Accessible.StaticText
                    Accessible.name: qsTr("Top %1% of the class").arg(win.standing.top) + ", " + (win.standing.shares ?? []).map(s => s.letter + " " + Math.round(s.share) + "%").join(", ")
                    RowLayout {
                        Txt { text: qsTr("Top %1% of the class").arg(win.standing.top); font.weight: Font.Medium; Layout.fillWidth: true }
                        Dim { text: qsTr("%1th percentile").arg(Math.round(win.standing.percentile ?? 0)) }
                    }
                    Item {
                        Layout.fillWidth: true
                        implicitHeight: 8
                        Row {
                            anchors.fill: parent
                            spacing: 2
                            Repeater {
                                model: win.standing.shares ?? []
                                Rectangle {
                                    required property var modelData
                                    width: Math.max(2, (classRank.width - 2 * ((win.standing.shares ?? []).length - 1)) * modelData.share / 100)
                                    height: 8; radius: 4
                                    color: modelData.mine ? theme.accent : win.hair
                                }
                            }
                        }
                        // Best on the left, so the top share is measured from there.
                        Rectangle { x: Math.min(parent.width - 2, parent.width * (100 - (win.standing.percentile ?? 0)) / 100); y: -3; width: 2; height: 14; radius: 1; color: win.ink }
                    }
                    Row {
                        spacing: 14
                        Repeater {
                            model: win.standing.shares ?? []
                            Dim { required property var modelData; text: modelData.letter + " " + Math.round(modelData.share) + "%"; font.pixelSize: 12; color: modelData.mine ? win.ink : theme.secondary }
                        }
                    }
                    Caption { leftPadding: 0; text: qsTr("Estimated from how many in the class got each letter, and where your grade sits in yours.") }
                }
                Segments { Layout.alignment: Qt.AlignHCenter; names: [qsTr("Final"), qsTr("What If"), qsTr("History")] }

                ColumnLayout {
                    id: finalTab
                    visible: win.tab === 0
                    readonly property var need: win.course && !win.finalExam.graded ? backend.needed(win.course, win.plan, win.plan.target ?? 90) : null
                    readonly property var result: win.verdict(need)
                    readonly property bool safe: need !== null && need <= 0
                    Layout.fillWidth: true
                    spacing: 10
                    ColumnLayout {
                        Layout.alignment: Qt.AlignHCenter
                        Layout.topMargin: 18
                        Layout.bottomMargin: 18
                        spacing: 6
                        Figure { Layout.alignment: Qt.AlignHCenter; text: win.finalExam.graded ? qsTr("Graded") : finalTab.result.text; color: win.finalExam.graded ? win.ink : finalTab.result.color; font.pixelSize: 68; font.weight: Font.DemiBold; font.letterSpacing: -2 }
                        Dim { Layout.alignment: Qt.AlignHCenter; visible: win.finalExam.graded; text: qsTr("Your final is already part of your grade."); font.pixelSize: 15 }
                        RowLayout {
                            Layout.alignment: Qt.AlignHCenter
                            visible: !win.finalExam.graded
                            spacing: 8
                            Dim { text: finalTab.safe ? qsTr("You'll finish with at least") : qsTr("needed on the final to finish with"); font.pixelSize: 15 }
                            NumField { name: qsTr("Goal"); Layout.preferredWidth: 52; horizontalAlignment: Text.AlignHCenter; value: win.plan.target ?? 90; onEdited: v => win.change("target", v) }
                            Dim { text: "%"; font.pixelSize: 15 }
                        }
                        // The usual range, and where the score that is needed falls.
                        ColumnLayout {
                            id: range
                            visible: finalTab.need !== null && !finalTab.safe && !!win.likely.count
                            readonly property real most: Math.max(100, win.likely.high ?? 0)
                            Layout.alignment: Qt.AlignHCenter
                            Layout.topMargin: 18
                            spacing: 10
                            Item {
                                implicitWidth: 360; implicitHeight: 18
                                Accessible.ignored: true
                                Rectangle { y: 6; width: parent.width; height: 6; radius: 3; color: win.fill }
                                Rectangle { y: 6; x: parent.width * (win.likely.low ?? 0) / range.most; width: Math.max(6, parent.width * ((win.likely.high ?? 0) - (win.likely.low ?? 0)) / range.most); height: 6; radius: 3; color: theme.accent }
                                Rectangle { x: Math.max(0, Math.min(1, (finalTab.need ?? 0) / range.most)) * (parent.width - 4); width: 4; height: 18; radius: 2; color: win.ink; border.width: 0 }
                            }
                            Dim { Layout.alignment: Qt.AlignHCenter; text: qsTr("%1 of %2–%3").arg(win.odds(finalTab.need)).arg(Math.round(win.likely.low ?? 0)).arg(win.pct(Math.round(win.likely.high ?? 0))).replace(/(credit) of .*/, "$1") }
                        }
                    }
                    Group {
                        visible: !win.finalExam.graded
                        Repeater {
                            model: scaleModel.rows
                            Cell {
                                id: goal
                                required property var modelData
                                required property int index
                                readonly property var need: win.course ? backend.needed(win.course, win.plan, modelData.from) : null
                                readonly property var result: win.verdict(need)
                                first: index === 0
                                Txt { text: goal.modelData.letter; textFormat: Text.PlainText; font.pixelSize: 15; font.weight: Font.Medium; Layout.preferredWidth: 28 }
                                Dim { text: qsTr("%1% overall").arg(goal.modelData.from); Layout.fillWidth: true }
                                Dim { text: win.inPoints(goal.need); font.features: { "tnum": 1 } }
                                Figure { text: goal.result.text; color: goal.result.color; font.pixelSize: 15; font.weight: Font.Medium; horizontalAlignment: Text.AlignRight; Layout.preferredWidth: 76; Layout.rightMargin: 4 }
                            }
                        }
                    }
                    Caption { visible: !win.finalExam.graded; text: !win.listed && !win.plan.byPoints && win.course?.percent === undefined ? qsTr("This class has no grade yet.") : qsTr("If nothing else changes before the final.") }
                    Group {
                        Layout.topMargin: 10
                        Cell {
                            first: true
                            Txt { text: qsTr("Final") }
                            Dim { text: win.listed ? win.finalExam.names : qsTr("Not in the gradebook yet"); textFormat: Text.PlainText; horizontalAlignment: Text.AlignRight; elide: Text.ElideRight; Layout.fillWidth: true; font.pixelSize: 14 }
                            Flat { text: win.listed ? qsTr("Change") : qsTr("Choose"); visible: (win.course?.assignments ?? []).length > 0; onClicked: choose.open() }
                        }
                        Cell {
                            visible: win.listed
                            Txt { text: qsTr("Points"); Layout.fillWidth: true }
                            Dim { text: win.finalExam.graded ? qsTr("Graded") : win.finalExam.possible; font.pixelSize: 14; Layout.rightMargin: 8 }
                        }
                        Cell {
                            visible: !win.listed
                            Txt { text: qsTr("Worth"); Layout.fillWidth: true }
                            NumField { visible: !win.plan.byPoints; name: qsTr("Final weight"); Layout.preferredWidth: 56; horizontalAlignment: Text.AlignRight; most: 100; value: win.plan.weight ?? 0; onEdited: v => win.change("weight", v) }
                            NumField { visible: !!win.plan.byPoints; name: qsTr("Final points"); Layout.preferredWidth: 56; horizontalAlignment: Text.AlignRight; value: win.plan.worth ?? 0; onEdited: v => win.change("worth", v) }
                            Pick {
                                readonly property var categories: (win.course?.categories ?? []).map(c => c.name)
                                Accessible.name: qsTr("What the final counts as")
                                model: [qsTr("% of grade")].concat(categories.length ? categories.map(c => qsTr("points in %1").arg(c)) : [qsTr("points")])
                                currentIndex: !win.plan.byPoints ? 0 : categories.length ? categories.indexOf(win.plan.category) + 1 : 1
                                onActivated: i => {
                                    const p = Object.assign({}, win.plan, {byPoints: i > 0, category: i > 0 ? categories[i - 1] ?? "" : win.plan.category})
                                    win.plan = p
                                    backend.setPlan(win.courseId, p)
                                    currentIndex = Qt.binding(() => !win.plan.byPoints ? 0 : categories.length ? categories.indexOf(win.plan.category) + 1 : 1)
                                }
                            }
                        }
                        Cell {
                            visible: !win.listed && !win.plan.byPoints
                            Toggle { Layout.fillWidth: true; text: qsTr("Include an earlier quarter"); checked: !!win.plan.combine; onToggled: win.change("combine", checked) }
                        }
                        Cell {
                            visible: !win.listed && !win.plan.byPoints && !!win.plan.combine
                            Txt { text: qsTr("Earlier grade"); Layout.fillWidth: true }
                            NumField { name: qsTr("Earlier quarter grade"); Layout.preferredWidth: 56; horizontalAlignment: Text.AlignRight; value: win.plan.earlier ?? 0; onEdited: v => win.change("earlier", v) }
                            Dim { text: qsTr("%  worth") }
                            NumField { name: qsTr("Earlier quarter weight"); Layout.preferredWidth: 56; horizontalAlignment: Text.AlignRight; most: 100; value: win.plan.earlierWeight ?? 0; onEdited: v => win.change("earlierWeight", v) }
                            Dim { text: "%"; Layout.rightMargin: 6 }
                        }
                    }
                }

                ColumnLayout {
                    visible: win.tab === 2
                    Layout.fillWidth: true
                    spacing: 10
                    Lines { visible: win.lone.length > 0; series: win.lone; Layout.fillWidth: true }
                    Caption { text: win.lone.length ? qsTr("Estimated from scores and due dates") : qsTr("Not enough graded work yet") }
                }

                ColumnLayout {
                    visible: win.tab === 1
                    Layout.fillWidth: true
                    spacing: 12
                    ColumnLayout {
                        Layout.alignment: Qt.AlignHCenter
                        Layout.topMargin: 12
                        spacing: 4
                        Figure { Layout.alignment: Qt.AlignHCenter; text: win.pct(win.whatIf); font.pixelSize: 56; font.weight: Font.DemiBold; font.letterSpacing: -1.5 }
                        RowLayout {
                            Layout.alignment: Qt.AlignHCenter
                            Dim { text: win.whatIf === null ? "" : qsTr("%1 with these scores").arg(backend.letter(win.whatIf)); font.pixelSize: 15 }
                            Flat { text: qsTr("Reset"); visible: Object.keys(win.replaced).length + win.added.length > 0; onClicked: { win.replaced = ({}); win.added = []; work.model = null; work.model = Qt.binding(() => win.ordered) } }
                        }
                    }
                    Group {
                        Layout.topMargin: 12
                        Cell {
                            first: true
                            Txt { text: qsTr("New score"); Layout.fillWidth: true }
                            NumField { id: newPoints; name: qsTr("New points"); Layout.preferredWidth: 56; horizontalAlignment: Text.AlignRight; value: 100; onEdited: v => value = v }
                            Dim { text: "/" }
                            NumField { id: newPossible; name: qsTr("New points possible"); Layout.preferredWidth: 56; value: 100; onEdited: v => value = v }
                            Pick { id: newCategory; visible: count > 0; Layout.preferredWidth: 150; model: (win.course?.categories ?? []).map(c => c.name) }
                            Flat { text: qsTr("Add"); Accessible.name: qsTr("Add assignment"); enabled: !newPoints.bad && !newPossible.bad
                                onClicked: win.added = win.added.concat([{category: newCategory.currentText, points: newPoints.typed, possible: newPossible.typed}]) }
                        }
                        Repeater {
                            model: win.added
                            Cell {
                                id: extra
                                required property var modelData
                                required property int index
                                Txt { text: extra.modelData.category || qsTr("Added"); textFormat: Text.PlainText; elide: Text.ElideRight; Layout.fillWidth: true }
                                Figure { text: qsTr("%1 / %2").arg(extra.modelData.points).arg(extra.modelData.possible); color: theme.secondary }
                                Flat { text: qsTr("Remove"); onClicked: win.added = win.added.filter((_, i) => i !== extra.index) }
                            }
                        }
                    }
                    Head { visible: work.count > 0; Layout.topMargin: 8; text: qsTr("Assignments") }
                    Group {
                        visible: work.count > 0
                        Repeater {
                            id: work
                            model: win.ordered
                            Cell {
                                id: item
                                required property var modelData
                                required property int index
                                readonly property bool open: modelData.counts && modelData.possible > 0 && !modelData.points
                                readonly property var ends: open && win.tab === 1 ? backend.outcomes(win.course, modelData) : []
                                first: index === 0
                                ColumnLayout {
                                    spacing: 1
                                    Txt { text: item.modelData.name; textFormat: Text.PlainText; elide: Text.ElideRight; Layout.fillWidth: true }
                                    Dim { text: [item.modelData.category, item.modelData.date, item.modelData.counts ? "" : qsTr("not counted")].filter(Boolean).join(" · "); textFormat: Text.PlainText; font.pixelSize: 12; elide: Text.ElideRight; Layout.fillWidth: true }
                                }
                                // What a zero, a 70 and full marks would make of the grade.
                                Repeater {
                                    model: item.ends
                                    ColumnLayout {
                                        required property var modelData
                                        required property int index
                                        visible: modelData !== null
                                        spacing: 1
                                        Layout.preferredWidth: 50
                                        Figure { text: modelData === null ? "" : win.brief(modelData); font.pixelSize: 13; Layout.alignment: Qt.AlignRight }
                                        Dim { text: [qsTr("if zero"), qsTr("if 70%"), qsTr("if full")][index]; font.pixelSize: 11; Layout.alignment: Qt.AlignRight }
                                    }
                                }
                                Dim { visible: item.modelData.possible === undefined; text: item.modelData.text; textFormat: Text.PlainText }
                                Field {
                                    visible: item.modelData.possible !== undefined
                                    enabled: item.modelData.counts
                                    name: qsTr("Score for %1").arg(item.modelData.name)
                                    Layout.preferredWidth: 60
                                    horizontalAlignment: Text.AlignRight
                                    text: win.replaced[item.modelData.id] ?? item.modelData.points ?? ""
                                    bad: text.trim() !== "" && isNaN(win.num(text))
                                    onTextEdited: {
                                        const r = Object.assign({}, win.replaced), v = win.num(text)
                                        if (isNaN(v) || v === item.modelData.points) delete r[item.modelData.id]
                                        else r[item.modelData.id] = v
                                        win.replaced = r
                                    }
                                }
                                Dim { visible: item.modelData.possible !== undefined; text: "/ " + item.modelData.possible; Layout.preferredWidth: 42; font.features: { "tnum": 1 } }
                            }
                        }
                    }
                    Caption { text: work.count ? qsTr("Only you see these changes.") : qsTr("No assignments yet.") }
                }
        }
    }

    QtObject { id: scaleModel; property var rows: backend.scale() }
    Connections { target: backend; function onChanged() { scaleModel.rows = backend.scale(); win.reloadRows() } }

    Panel {
        id: signIn
        title: qsTr("Sign In")
        onOpened: { url.text = backend.config.url ?? ""; user.text = backend.config.user ?? ""; pass.text = ""; signProblem.text = ""; url.forceActiveFocus() }
        function go() { signProblem.text = backend.signIn(url.text, user.text, pass.text); if (!signProblem.text) close() }
        ColumnLayout {
            width: parent.width
            spacing: 12
            Dim { Layout.fillWidth: true; wrapMode: Text.Wrap; text: qsTr("Your StudentVUE login. The password stays on this computer and only goes to your school.") }
            Dim { text: qsTr("Address, such as https://district.edupoint.com") }
            Field { id: url; Layout.fillWidth: true; name: qsTr("StudentVUE address"); onAccepted: signIn.go() }
            Field { id: user; Layout.fillWidth: true; placeholderText: qsTr("User name"); onAccepted: signIn.go() }
            Field { id: pass; Layout.fillWidth: true; placeholderText: qsTr("Password"); echoMode: TextInput.Password; onAccepted: signIn.go() }
            Dim { Layout.fillWidth: true; wrapMode: Text.Wrap; text: qsTr("Google or Microsoft sign-in won't work here.") }
            Problem { id: signProblem }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                spacing: 8
                Btn { text: qsTr("Sign Out"); visible: win.signedIn; onClicked: { backend.signOut(); signIn.close() } }
                Btn { text: qsTr("Cancel"); onClicked: signIn.close() }
                Btn { text: qsTr("Sign In"); primary: true; enabled: !backend.busy; onClicked: signIn.go() }
            }
        }
    }
    Panel {
        id: choose
        title: qsTr("Choose Your Final")
        property var ids: []
        onOpened: ids = win.finalExam.ids
        function save(finals) {
            const p = Object.assign({}, win.plan)
            if (finals) p.finals = finals; else delete p.finals
            win.plan = p
            backend.setPlan(win.courseId, p)
            close()
        }
        ColumnLayout {
            width: parent.width
            spacing: 12
            Dim { Layout.fillWidth: true; wrapMode: Text.Wrap; text: qsTr("Select every part of it, or nothing if it isn't listed.") }
            ListView {
                Layout.fillWidth: true
                implicitHeight: Math.min(contentHeight, win.height - 300)
                clip: true
                ScrollBar.vertical: ScrollBar {}
                // Ungraded first.
                model: choose.visible ? (win.course?.assignments ?? []).filter(a => a.counts && a.possible > 0).sort((a, b) => !!a.points - !!b.points) : []
                delegate: CheckBox {
                    id: choice
                    required property var modelData
                    width: ListView.view.width
                    checked: choose.ids.includes(modelData.id)
                    text: modelData.name
                    contentItem: ColumnLayout {
                        spacing: 0
                        Txt { Layout.leftMargin: choice.indicator.width + 8; text: choice.modelData.name; textFormat: Text.PlainText; elide: Text.ElideRight; Layout.fillWidth: true }
                        Dim { Layout.leftMargin: choice.indicator.width + 8; text: [choice.modelData.category, choice.modelData.text].join(" · "); textFormat: Text.PlainText; elide: Text.ElideRight; Layout.fillWidth: true }
                    }
                    onToggled: choose.ids = checked ? choose.ids.concat([modelData.id]) : choose.ids.filter(i => i !== modelData.id)
                }
            }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                spacing: 8
                Btn { text: qsTr("Automatic"); onClicked: choose.save(null) }
                Btn { text: qsTr("Cancel"); onClicked: choose.close() }
                Btn { text: qsTr("Done"); primary: true; onClicked: choose.save(choose.ids) }
            }
        }
    }
    Panel {
        id: settings
        title: qsTr("Settings")
        property string sent
        onOpened: {
            notify.checked = backend.config.notify ?? true; mail.checked = backend.config.mail ?? false; phone.checked = backend.config.phone ?? false; pc.checked = backend.config.pc ?? false
            email.text = backend.config.email === backend.config.smtpUser ? "" : backend.config.email ?? ""
            settingsProblem.text = ""; sent = ""
            profileName.text = backend.profiles.find(p => p.id === backend.profile)?.name ?? ""
            scaleText.text = backend.scale().map(r => r.letter + " " + r.from).join(", ")
        }
        function save() {
            const out = scaleText.text.split(",").map(s => s.trim().match(/^(\S{1,4})\s+(\d+(?:\.\d+)?)$/))
            if (out.some(m => !m)) { settingsProblem.text = qsTr("Write the letter scale like: A 90, B 80, C 70"); return false }
            settingsProblem.text = backend.renameProfile(profileName.text) || backend.saveAlerts(notify.checked, mail.checked, email.text.trim(), phone.checked, pc.checked)
            if (settingsProblem.text) return false
            backend.setScale(out.map(m => ({letter: m[1], from: Number(m[2])})).sort((a, b) => b.from - a.from))
            return true
        }
        Connections { target: backend; function onTested(problem) { settingsProblem.text = problem; settings.sent = problem ? "" : qsTr("Sent.") } }
        ColumnLayout {
            width: parent.width
            spacing: 8
            RowLayout {
                Dim { text: qsTr("Signed in as %1").arg(backend.config.user ?? ""); textFormat: Text.PlainText; elide: Text.ElideRight; Layout.fillWidth: true }
                Flat { text: qsTr("Account"); onClicked: { settings.close(); signIn.open() } }
            }
            Dim { text: qsTr("Profile name") }
            RowLayout {
                spacing: 8
                Field { id: profileName; Layout.fillWidth: true; name: qsTr("Profile name") }
                Flat { text: qsTr("Remove"); visible: backend.profiles.length > 1; onClicked: { settings.close(); dropProfile.open() } }
            }
            Dim { text: qsTr("Letter scale") }
            Field { id: scaleText; Layout.fillWidth: true; name: qsTr("Letter scale") }
            Dim { text: Qt.platform.os === "windows" || backend.config.pc ? qsTr("When a grade changes · your PC checks every 10 minutes") : qsTr("When a grade changes · checked every 30 minutes") }
            Toggle { Layout.fillWidth: true; id: notify; visible: Qt.platform.os !== "windows"; text: qsTr("Notify me here") }
            Toggle { Layout.fillWidth: true; id: pc; visible: backend.config.pc !== undefined; text: qsTr("My PC sends email and phone alerts") }
            Toggle { Layout.fillWidth: true; id: mail; text: qsTr("Email me") }
            Field { id: email; visible: mail.checked; Layout.fillWidth: true; placeholderText: qsTr("Send to (blank for the sender)") }
            Toggle { Layout.fillWidth: true; id: phone; text: qsTr("Alert my phone") }
            RowLayout {
                visible: phone.checked
                Dim { Layout.fillWidth: true; wrapMode: Text.Wrap
                    text: backend.config.topic ? qsTr("Subscribe to %1 in the free ntfy app. Alerts pass through ntfy.sh, so keep the name private.").arg(backend.config.topic) : qsTr("Save to get your ntfy name.") }
                Flat { text: qsTr("Copy"); visible: !!backend.config.topic; onClicked: backend.copy(backend.config.topic) }
            }
            Problem { id: settingsProblem }
            Txt { visible: settings.sent !== ""; text: settings.sent; color: theme.green }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                spacing: 8
                Btn { text: qsTr("Send Test"); visible: mail.checked || phone.checked; enabled: !backend.busy; onClicked: { settings.sent = ""; if (settings.save()) backend.test() } }
                Btn { text: qsTr("Cancel"); onClicked: settings.close() }
                Btn { text: qsTr("Save"); primary: true; onClicked: if (settings.save()) settings.close() }
            }
        }
    }
    Panel {
        id: newProfile
        title: qsTr("New Profile")
        onOpened: { newName.text = ""; newProblem.text = ""; newName.forceActiveFocus() }
        function go() { newProblem.text = backend.addProfile(newName.text); if (!newProblem.text) close() }
        ColumnLayout {
            width: parent.width
            spacing: 12
            Dim { Layout.fillWidth: true; wrapMode: Text.Wrap; text: qsTr("It gets its own login, alerts, letter scale and history. All profiles are checked.") }
            Field { id: newName; Layout.fillWidth: true; name: qsTr("Profile name"); onAccepted: newProfile.go() }
            Problem { id: newProblem }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                spacing: 8
                Btn { text: qsTr("Cancel"); onClicked: newProfile.close() }
                Btn { text: qsTr("Next"); primary: true; onClicked: newProfile.go() }
            }
        }
    }
    Panel {
        id: dropProfile
        title: qsTr("Remove Profile?")
        onOpened: dropProblem.text = ""
        ColumnLayout {
            width: parent.width
            spacing: 12
            Txt { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; text: qsTr("“%1”, its grade history, settings and saved passwords will be deleted from this computer.").arg(backend.profiles.find(p => p.id === backend.profile)?.name ?? "") }
            Dim { visible: !!backend.config.pc; Layout.fillWidth: true; wrapMode: Text.Wrap; text: qsTr("Your PC keeps checking it until you run bin/to-pc again.") }
            Problem { id: dropProblem }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                spacing: 8
                Btn { text: qsTr("Cancel"); onClicked: dropProfile.close() }
                Btn { text: qsTr("Remove"); onClicked: { dropProblem.text = backend.removeProfile(); if (!dropProblem.text) dropProfile.close() } }
            }
        }
    }
    Panel {
        id: gpaPanel
        title: qsTr("GPA")
        width: Math.min(560, win.width - 40)
        ColumnLayout {
            width: parent.width
            spacing: 10
            Dim { Layout.fillWidth: true; wrapMode: Text.Wrap; text: qsTr("Try out letters. Honors and AP add a point for a C or better.") }
            ListView {
                Layout.fillWidth: true
                implicitHeight: Math.min(contentHeight, win.height - 320)
                clip: true
                spacing: 6
                ScrollBar.vertical: ScrollBar {}
                model: gpaPanel.visible ? win.rows : []
                delegate: RowLayout {
                    id: mark
                    required property var modelData
                    width: ListView.view.width
                    spacing: 8
                    Txt { text: mark.modelData.course.title; textFormat: Text.PlainText; elide: Text.ElideRight; Layout.fillWidth: true }
                    Pick {
                        Layout.preferredWidth: 78
                        Accessible.name: qsTr("Letter for %1").arg(mark.modelData.course.title)
                        model: ["A", "A-", "B+", "B", "B-", "C+", "C", "C-", "D+", "D", "D-", "F"]
                        displayText: (win.pretend[mark.modelData.course.id] ?? mark.modelData.letter) || "–"
                        onActivated: i => { const p = Object.assign({}, win.pretend); p[mark.modelData.course.id] = model[i]; win.pretend = p }
                    }
                    Pick {
                        Layout.preferredWidth: 140
                        Accessible.name: qsTr("Level of %1").arg(mark.modelData.course.title)
                        model: [qsTr("Regular"), qsTr("Honors / AP"), qsTr("Not in GPA")]
                        currentIndex: mark.modelData.level
                        onActivated: i => { const l = Object.assign({}, backend.config.levels ?? {}); l[mark.modelData.course.id] = i; backend.set("levels", l) }
                    }
                }
            }
            Toggle { Layout.fillWidth: true; text: qsTr("Count + and −"); checked: !!backend.config.plusMinus; onToggled: backend.set("plusMinus", checked) }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                spacing: 8
                Btn { text: qsTr("Reset Letters"); visible: Object.keys(win.pretend).length > 0; onClicked: win.pretend = ({}) }
                Btn { text: qsTr("Done"); primary: true; onClicked: gpaPanel.close() }
            }
        }
    }
    Panel {
        id: pastPanel
        title: qsTr("All Semesters")
        width: Math.min(560, win.width - 40)
        function save(list) { backend.set("semesters", list) }
        ColumnLayout {
            width: parent.width
            spacing: 12
            Dim { Layout.fillWidth: true; wrapMode: Text.Wrap; text: qsTr("Finals saves each semester from now on. Add older ones yourself.") }
            ListView {
                Layout.fillWidth: true
                implicitHeight: Math.min(contentHeight, win.height - 340)
                clip: true
                spacing: 4
                ScrollBar.vertical: ScrollBar {}
                model: win.past
                delegate: RowLayout {
                    id: term
                    required property var modelData
                    required property int index
                    width: ListView.view.width
                    spacing: 14
                    Txt { text: term.modelData.label; textFormat: Text.PlainText; elide: Text.ElideRight; Layout.fillWidth: true }
                    Dim { text: qsTr("%n classes", "", term.modelData.count) }
                    Txt { text: term.modelData.gpa.toFixed(2); font.bold: true }
                    Dim { text: qsTr("%1 weighted").arg(term.modelData.weighted.toFixed(2)) }
                    Flat { visible: term.modelData.own; text: qsTr("Remove")
                        onClicked: { const own = win.past.filter(p => p.own), i = term.index - (win.past.length - own.length); pastPanel.save(own.filter((_, k) => k !== i)) } }
                }
            }
            Field { id: termName; Layout.fillWidth: true; placeholderText: qsTr("Semester, like 2025–26 Fall") }
            RowLayout {
                spacing: 8
                Dim { text: qsTr("GPA") }
                NumField { id: termGpa; name: qsTr("GPA"); Layout.preferredWidth: 64; most: 5; onEdited: v => value = v }
                Dim { text: qsTr("Weighted") }
                NumField { id: termWeighted; name: qsTr("Weighted GPA"); Layout.preferredWidth: 64; most: 6; onEdited: v => value = v }
                Dim { text: qsTr("Classes") }
                NumField { id: termCount; name: qsTr("Number of classes"); Layout.preferredWidth: 56; most: 20; onEdited: v => value = v }
                Item { Layout.fillWidth: true }
                Btn {
                    text: qsTr("Add")
                    enabled: termName.text.trim() !== "" && termGpa.typed > 0 && termCount.typed >= 1 && !termGpa.bad && !termWeighted.bad && !termCount.bad
                    onClicked: {
                        pastPanel.save(win.past.filter(p => p.own).concat([{label: termName.text.trim(), gpa: termGpa.typed, weighted: termWeighted.typed || termGpa.typed, count: Math.round(termCount.typed)}]))
                        termName.text = ""
                        for (const f of [termGpa, termWeighted, termCount]) { f.value = 0; f.text = "" }
                    }
                }
            }
            Btn { Layout.alignment: Qt.AlignRight; text: qsTr("Done"); primary: true; onClicked: pastPanel.close() }
        }
    }
    Panel {
        id: help
        title: qsTr("Shortcuts")
        Txt { text: qsTr("Up / Down   Previous or next class\nO   Home\nC   Compare\n1 / 2 / 3   Final, What if, History\nR   Check grades now\nS   Settings\nP   Next profile\n?   This list\nQ   Quit") }
    }
}
