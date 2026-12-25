import QtQuick
import QtQuick.Layouts
import GetUp

// Where the stream goes: one destination, or a list of them that start and stop on their own, and the settings of the selected one. The page
// only knows whether a stream key is saved (encrypted for this Windows user, outside the profile file); it gets the key itself only while the user asks to see it.
SettingsPage {
    id: root
    readonly property var s: studio ? studio.streamSettings : ({})
    readonly property var list: studio ? studio.destinations : []
    readonly property bool several: list.length > 1
    readonly property var st: list.find(d => d.selected) || ({ id: "", name: "", state: "idle", outcome: "", error: "" })
    readonly property var plan: studio ? studio.streamPlan : ({ count: 0, share: 0, fit: "unknown", uploadText: "", crowded: false, encodingText: "", loadText: "", overloaded: false, fitKbps: 0, oneKbps: 0,
                                                                adviceText: "", adviceLow: false, moreKbps: 0, twitchText: "", twitchWorse: false })
    function planColor(fine) { return plan.fit === "no" ? Theme.danger : plan.fit === "tight" ? Theme.warning : fine }
    signal encoderAsked()
    property bool confirmRemove: false
    readonly property string selectedId: st.id
    onSelectedIdChanged: { hideKey(); confirmRemove = false }
    function choose(id) { // the focus leaves the form first, so that what is being typed goes to the destination it was typed for
        root.forceActiveFocus()
        studio.selectDestination(id)
    }
    function set(key, v) { hideKey(); studio.setStreamSetting(key, v) }
    property string shownKey: ""
    function hideKey() { shownKey = "" }
    readonly property bool onScreen: visible && Window.visibility !== Window.Hidden && Window.visibility !== Window.Minimized
    readonly property bool inUse: Window.activeFocusItem !== null // not Window.active, which stays true while the main window is in use
    onOnScreenChanged: hideKey()
    onInUseChanged: hideKey()
    onShownKeyChanged: if (shownKey === "") uncover.restart(); else uncover.stop()
    Timer { running: root.shownKey !== ""; interval: 20000; onTriggered: root.hideKey() }
    Timer { id: uncover; interval: 300; onTriggered: root.studio.concealStreamKey(root.Window.window) } // captures see the window again once the key is off the screen

    SettingsPage.Note {
        objectName: "streamError"
        visible: !root.several && root.st.outcome === "failed"
        Layout.leftMargin: 0
        color: Theme.danger
        font.pixelSize: Theme.fontControl
        text: "The last stream failed. " + root.st.error
    }
    SettingsPage.Note {
        objectName: "streamProblem"
        visible: !root.several && root.st.state === "idle" && root.st.outcome !== "failed" && !!root.st.problem
        Layout.leftMargin: 0
        color: Theme.warning
        font.pixelSize: Theme.fontControl
        text: "Not ready yet. " + (root.st.problem || "")
    }
    SettingsPage.Group {
        visible: root.several
        title: "Destinations"
        Repeater {
            model: root.list.length
            delegate: Rectangle {
                id: row
                required property int index
                readonly property var d: root.list[index] || ({ id: "", name: "", state: "idle", outcome: "", text: "", problem: "", enabled: false, selected: false, kbps: 0, dropped: 0 })
                readonly property bool on: d.state !== "idle"
                objectName: "destination" + index
                Layout.fillWidth: true
                implicitHeight: body.implicitHeight + Theme.space2 * 2
                radius: Theme.radiusMd
                color: d.selected ? Theme.surfaceSelected : Theme.surfaceRaised
                Accessible.role: Accessible.ListItem
                Accessible.name: d.name + ", " + status.text
                RowLayout {
                    id: body
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.margins: Theme.space2
                    spacing: Theme.space2
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 0
                        GCheck {
                            id: tick
                            Layout.fillWidth: true
                            text: row.d.name
                            checked: row.d.enabled
                            Accessible.name: "Go live starts " + row.d.name
                            onClicked: { root.studio.enableDestination(row.d.id, checked); checked = Qt.binding(() => row.d.enabled) }
                        }
                        Text {
                            id: status
                            objectName: "destinationStatus" + row.index
                            Layout.fillWidth: true
                            Layout.leftMargin: tick.leftPadding + tick.indicator.width + Theme.space2 // under the name
                            wrapMode: Text.Wrap
                            color: row.d.outcome === "failed" ? Theme.danger : row.on ? (row.d.state === "live" ? Theme.textPrimary : Theme.warning) : row.d.problem !== "" ? Theme.warning : Theme.textSecondary
                            font.pixelSize: Theme.fontCaption
                            font.features: { "tnum": 1 }
                            text: (row.d.vertical ? "Vertical. " : "") + (row.d.state === "live" ? row.d.text + "  " + Math.round(row.d.kbps) + " kbps  dropped " + row.d.dropped
                                : row.on || row.d.outcome === "failed" ? row.d.text : row.d.problem !== "" ? "Not ready. " + row.d.problem : row.d.text || "Ready")
                            Accessible.ignored: true
                        }
                    }
                    GButton {
                        objectName: "destinationEdit" + row.index
                        Layout.alignment: Qt.AlignVCenter
                        text: "Edit"
                        selected: row.d.selected
                        Accessible.name: "Edit " + row.d.name
                        Accessible.description: selected ? "Selected" : ""
                        onClicked: root.choose(row.d.id)
                    }
                    GButton {
                        objectName: "destinationSwitch" + row.index
                        Layout.alignment: Qt.AlignVCenter
                        Layout.preferredWidth: 88 * Theme.textScale // the same for Start, Stop and busy
                        enabled: root.studio !== null && root.studio.engineReady && row.d.state !== "stopping"
                        text: row.on ? "Stop" : "Start"
                        danger: row.on
                        busy: row.on && row.d.state !== "live"
                        Accessible.name: (row.on ? "Stop sending to " : "Start sending to ") + row.d.name
                        onClicked: row.on ? root.studio.stopDestination(row.d.id) : root.studio.startDestination(row.d.id)
                    }
                }
            }
        }
        SettingsPage.Note { Layout.leftMargin: 0; text: "Go live starts the ones that are on together. Each has its own connection: if one drops, the others go on." }
        SettingsPage.Note {
            objectName: "twitchText"
            visible: text !== ""
            Layout.leftMargin: 0
            color: root.plan.twitchWorse ? Theme.warning : Theme.textTertiary
            text: root.plan.twitchText
        }
        GButton {
            objectName: "twitchRules"
            visible: root.plan.twitchText !== ""
            text: "Read the rules of Twitch"
            Accessible.description: "Opens in your browser"
            onClicked: Qt.openUrlExternally("https://help.twitch.tv/s/article/simulcasting-guidelines")
        }
    }
    SettingsPage.Group {
        title: root.several ? root.st.name : "Destination"
        lock: root.st.state !== "idle" ? root.streamLock : "" // the others may go on: one that failed is corrected meanwhile
        SettingsPage.Field {
            objectName: "destinationName"
            visible: root.several
            label: "Name"
            value: root.s.name !== undefined ? root.s.name : ""
            onCommitted: (v) => root.set("name", v)
        }
        SettingsPage.Entry {
            label: "Service"
            GCombo {
                id: service
                Layout.fillWidth: true
                current: root.s.service !== undefined ? root.s.service : ""
                readonly property var first: [{ label: "Twitch", value: "Twitch" }, { label: "YouTube", value: "YouTube - RTMPS" }, { label: "TikTok", value: "TikTok" }, { label: "Custom server", value: "" }]
                model: first.concat((root.studio ? root.studio.streamServices : []).filter(n => !first.some(f => f.value === n)).map(n => ({ label: n, value: n })))
                spokenName: "Service"
                onPicked: (v) => root.set("service", v)
            }
        }
        SettingsPage.Entry {
            label: "Picture"
            also: "format orientation aspect ratio TikTok phone"
            GCombo {
                objectName: "destinationPicture"
                Layout.fillWidth: true
                current: root.s.picture !== undefined ? root.s.picture : "horizontal"
                readonly property var size: root.studio ? root.studio.videoSettings : ({ width: 1920, height: 1080 })
                model: [{ label: "Horizontal, " + size.width + "x" + size.height, value: "horizontal" }, { label: "Vertical, 1080x1920", value: "vertical" }]
                spokenName: "Picture that this destination gets"
                onPicked: (v) => root.set("picture", v)
            }
        }
        SettingsPage.Field {
            visible: !!root.s.typedServer
            label: "Server address"
            value: root.s.server !== undefined ? root.s.server : ""
            onCommitted: (v) => root.set("server", v)
        }
        SettingsPage.Entry {
            visible: !root.s.typedServer
            label: "Server"
            GCombo {
                Layout.fillWidth: true
                current: root.s.server !== undefined ? root.s.server : ""
                model: root.studio ? root.studio.streamServers : []
                spokenName: "Server"
                onPicked: (v) => root.set("server", v)
            }
        }
        SettingsPage.Note {
            visible: !!root.s.serverHidden
            text: "The part after \"?\" is hidden and saved encrypted. To change the address, type all of it."
        }
        SettingsPage.Note {
            visible: !!root.s.warning
            color: Theme.warning
            text: root.s.warning !== undefined ? root.s.warning : ""
        }
        GridLayout {
            id: keyRow
            Layout.fillWidth: true
            columnSpacing: Theme.space2
            rowSpacing: Theme.space2
            readonly property bool narrow: !!root.s.hasKey && width < 500 // the buttons go under the field
            columns: 3
            SettingsPage.Field {
                Layout.columnSpan: keyRow.narrow ? 3 : 1
                secret: true
                label: root.s.hasKey ? "New stream key" : "Stream key"
                value: ""
                onCommitted: (v) => root.set("key", v)
            }
            GButton {
                objectName: "showKey"
                visible: !!root.s.hasKey
                Layout.leftMargin: keyRow.narrow ? Theme.formLabel + Theme.space3 : 0
                text: root.shownKey !== "" ? "Hide key" : "Show key"
                onClicked: if (root.shownKey !== "") root.hideKey(); else root.shownKey = root.studio.revealStreamKey(root.Window.window)
            }
            GButton {
                visible: !!root.s.hasKey
                text: "Clear key"
                onClicked: root.set("key", "")
            }
            Item { visible: keyRow.narrow; Layout.fillWidth: true }
        }
        SettingsPage.Entry {
            visible: root.shownKey !== ""
            label: "Saved key"
            TextEdit {
                objectName: "shownKey"
                Layout.fillWidth: true
                Layout.alignment: Qt.AlignVCenter
                activeFocusOnTab: true
                readOnly: true
                selectByMouse: true
                wrapMode: TextEdit.WrapAnywhere
                textFormat: TextEdit.PlainText
                text: root.shownKey
                color: Theme.textPrimary
                selectionColor: Theme.accent
                selectedTextColor: Theme.accentOn
                font.pixelSize: Theme.fontControl
                Accessible.name: "Saved stream key"
            }
        }
        SettingsPage.Note {
            text: root.shownKey !== "" ? "It hides after 20 seconds or when you leave this window. Meanwhile your stream and recordings cannot capture this window."
                : root.s.hasKey ? "A key is saved with this profile, encrypted for your Windows user. It is never exported. Type another one to replace it."
                                : "Paste the key from your streaming service. It is saved encrypted for your Windows user."
        }
        SettingsPage.Check {
            objectName: "twitchTest"
            visible: root.s.service === "Twitch"
            text: "Send a test that Twitch does not show to viewers"
            checked: !!root.s.test
            onClicked: { root.set("test", checked); checked = Qt.binding(() => !!root.s.test) }
        }
        SettingsPage.Note {
            visible: !!root.s.test
            color: Theme.warning
            text: "Your channel does not go live while this is on. Twitch Inspector tells how the test arrives."
        }
        SettingsPage.Entry {
            visible: root.several || root.s.ownBitrate > 0
            label: "Video bitrate"
            GCombo {
                objectName: "ownBitrate"
                Layout.fillWidth: true
                current: root.s.ownBitrate > 0 ? "own" : "all"
                model: [{ label: "The one of all, " + root.s.videoBitrate + " kbps", value: "all" }, { label: "Its own", value: "own" }]
                spokenName: "Video bitrate of " + root.st.name
                onPicked: (v) => root.set("ownBitrate", v === "own" ? root.s.videoBitrate : 0)
            }
        }
        SettingsPage.Field {
            visible: root.s.ownBitrate > 0
            label: "Its bitrate"
            unit: "kbps"
            numeric: true
            from: 100
            to: 100000
            stepSize: 100
            value: root.s.ownBitrate !== undefined ? root.s.ownBitrate : 0
            onCommitted: (v) => root.set("ownBitrate", v)
        }
        SettingsPage.Note {
            objectName: "adviceText"
            visible: text !== ""
            color: root.plan.adviceLow ? Theme.warning : Theme.textTertiary
            text: root.plan.adviceText
        }
        GButton {
            objectName: "useMore"
            visible: root.plan.moreKbps > 0
            Layout.leftMargin: Theme.formLabel + Theme.space3
            text: "Send " + root.plan.moreKbps + " kbps"
            Accessible.description: "It fits in your upload"
            onClicked: root.set(root.several || root.s.ownBitrate > 0 ? "ownBitrate" : "videoBitrate", root.plan.moreKbps)
        }
        GButton {
            objectName: "removeDestination"
            visible: root.several
            Layout.leftMargin: Theme.formLabel + Theme.space3
            danger: true
            text: root.confirmRemove ? "Confirm: remove '" + root.st.name + "' and its key" : "Remove destination"
            onClicked: {
                if (!root.confirmRemove) return root.confirmRemove = true
                root.forceActiveFocus()
                root.studio.removeDestination(root.selectedId)
            }
        }
    }
    SettingsPage.Group { // not locked while it streams: that is when its page is needed
        objectName: "platform"
        visible: !!root.s.service
        title: "On " + (root.s.serviceName || "")
        SettingsPage.Note {
            objectName: "platformText"
            Layout.leftMargin: 0
            color: Theme.textSecondary
            text: root.s.service === "Twitch" ? "Copy your stream key from the Twitch dashboard. Your channel is live as soon as Twitch gets the stream, unless you send a test. GetUp encrypts the connection."
                : root.s.service === "YouTube - RTMPS" ? "Copy your stream key from the Live Control Room. Choose there who can watch: for adults a stream starts as public. Then start the stream in GetUp, wait for the preview there and press Go live. With Auto-start on, YouTube goes live as soon as it gets the stream. The first time, YouTube can take up to 24 hours to turn live streaming on."
                : root.s.service === "TikTok" ? "Copy the server address and the stream key from LIVE Center, and set the title and who can watch there. TikTok decides which accounts can stream from other programs. If yours has no address and key there, it does not have that access yet, and GetUp cannot get it for you."
                : "Copy your stream key from its page. Once GetUp is sending, check there that your channel is live."
        }
        RowLayout {
            spacing: Theme.space2
            GButton {
                objectName: "keyPage"
                visible: !!root.s.keyPage
                text: root.s.service === "Twitch" ? "Open the Twitch dashboard" : root.s.service === "YouTube - RTMPS" ? "Open the Live Control Room" : root.s.service === "TikTok" ? "Open LIVE Center" : "Open its page"
                Accessible.description: "Opens in your browser"
                onClicked: Qt.openUrlExternally(root.s.keyPage)
            }
            GButton {
                objectName: "twitchInspector"
                visible: !!root.s.test
                text: "Open Twitch Inspector"
                Accessible.description: "Opens in your browser"
                onClicked: Qt.openUrlExternally("https://inspector.twitch.tv/")
            }
        }
    }
    RowLayout {
        Layout.fillWidth: true
        spacing: Theme.space3
        GButton {
            objectName: "addDestination"
            enabled: root.studio !== null && root.studio.engineReady
            text: "Add destination"
            onClicked: {
                root.forceActiveFocus()
                root.studio.addDestination()
                service.forceActiveFocus(Qt.TabFocusReason)
            }
        }
        SettingsPage.Note { Layout.leftMargin: 0; text: "Stream to several places at once. Your upload carries a full stream for each." }
    }
    SettingsPage.Group {
        title: "Upload and encoding"
        SettingsPage.Field {
            objectName: "uploadSpeed"
            label: "Your upload speed"
            unit: "Mbps"
            numeric: true
            from: 0
            to: 10000
            value: root.s.uploadMbps !== undefined ? root.s.uploadMbps : 0
            onCommitted: (v) => root.set("uploadMbps", v)
        }
        SettingsPage.Note { text: "Take it from a speed test while nothing else uses the connection. GetUp does not measure it. Leave 0 if you do not know it." }
        Rectangle { // how much of the upload the streams take, and a mark where it starts to be too much. The text below says the same
            objectName: "uploadBar"
            visible: root.plan.count > 0 && root.plan.fit !== "unknown"
            Layout.fillWidth: true
            Layout.leftMargin: Theme.formLabel + Theme.space3
            implicitHeight: 10
            radius: height / 2
            color: Theme.canvas
            border.color: Theme.borderControl
            Rectangle {
                x: 2
                y: 2
                width: Math.max(height, (parent.width - 4) * Math.min(1, root.plan.share))
                height: parent.height - 4
                radius: height / 2
                color: root.planColor(Theme.accent)
            }
            Rectangle { x: Math.round(parent.width * 0.75); y: -3; width: 2; height: parent.height + 6; color: Theme.textSecondary }
        }
        SettingsPage.Note {
            objectName: "uploadText"
            visible: text !== ""
            color: root.planColor(Theme.textSecondary)
            text: root.plan.count > 0 ? root.plan.uploadText : "Nothing to add up yet: no destination that is on is ready."
        }
        SettingsPage.Note {
            objectName: "encodingText"
            visible: text !== ""
            color: root.plan.crowded ? Theme.warning : Theme.textSecondary
            text: root.plan.encodingText
        }
        SettingsPage.Note {
            objectName: "loadText"
            visible: text !== ""
            color: root.plan.overloaded ? Theme.warning : Theme.textSecondary
            font.features: { "tnum": 1 }
            text: root.plan.loadText
        }
        GButton {
            objectName: "limitToFit"
            visible: root.plan.fitKbps > 0
            Layout.leftMargin: Theme.formLabel + Theme.space3
            text: "Lower the video to " + root.plan.fitKbps + " kbps"
            Accessible.description: "So that the streams leave room in your upload"
            onClicked: root.studio.limitStreams(root.plan.fitKbps)
        }
        GButton {
            objectName: "limitToOne"
            visible: root.plan.oneKbps > 0 && root.plan.oneKbps !== root.plan.fitKbps
            Layout.leftMargin: Theme.formLabel + Theme.space3
            text: "Use " + root.plan.oneKbps + " kbps for all"
            Accessible.description: "Your computer then encodes the picture once"
            onClicked: root.studio.limitStreams(root.plan.oneKbps)
        }
        GButton {
            objectName: "chooseEncoder"
            visible: root.plan.crowded && root.st.state === "idle"
            Layout.leftMargin: Theme.formLabel + Theme.space3
            text: "Choose another encoder"
            onClicked: root.encoderAsked()
        }
    }
}
