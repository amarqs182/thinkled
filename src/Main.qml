import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

ApplicationWindow {
    id: win
    width: 980
    height: 680
    minimumWidth: 740
    minimumHeight: 520
    visible: true
    title: "ThinkLED"
    color: theme.background

    Material.theme: theme.light ? Material.Light : Material.Dark
    Material.accent: theme.accent
    Material.background: theme.background
    Material.foreground: theme.foreground

    readonly property bool rightToLeft: Qt.application.layoutDirection === Qt.RightToLeft
    // 0 = Default (idle) settings, 1 = Event rules.
    property int mode: 0
    readonly property bool modalOpen: helpPopup.opened

    onActiveChanged: backend.setWindowActive(active)

    readonly property var animationOptions: [
        { id: "off", label: qsTr("Off") },
        { id: "solid", label: qsTr("Solid") },
        { id: "blink_slow", label: qsTr("Slow blink") },
        { id: "blink_fast", label: qsTr("Fast blink") },
        { id: "pulse", label: qsTr("Pulse") },
        { id: "heartbeat", label: qsTr("Heartbeat") },
        { id: "double_flash", label: qsTr("Double flash") },
        { id: "sos", label: qsTr("SOS") }
    ]

    readonly property var colorSwatches: [
        { hex: "#FFFFFF", label: qsTr("White") },
        { hex: "#FF2020", label: qsTr("Red") },
        { hex: "#00E676", label: qsTr("Green") },
        { hex: "#FFB300", label: qsTr("Amber") },
        { hex: "#38BDF8", label: qsTr("Blue") },
        { hex: "#C084FC", label: qsTr("Purple") }
    ]

    function ledTitle(ledId) {
        return ledId === "lid" ? qsTr("Lid logo dot") : qsTr("Fingerprint / Power")
    }

    function ledSubtitle(ledId) {
        return ledId === "lid" ? qsTr("ThinkPad 'i' dot on display lid") : qsTr("Power button & fingerprint ring")
    }

    function hardwareColorLabel(hwColor) {
        if (hwColor === "red") return qsTr("Monochrome red")
        if (hwColor === "white") return qsTr("Monochrome white")
        return qsTr("Multicolor RGB")
    }

    function animationIndex(animId) {
        for (let i = 0; i < animationOptions.length; ++i) {
            if (animationOptions[i].id === animId) return i
        }
        return 1
    }

    function animationLabel(animId) {
        for (let i = 0; i < animationOptions.length; ++i) {
            if (animationOptions[i].id === animId) return animationOptions[i].label
        }
        return animId
    }

    function eventTitle(eventId) {
        switch (eventId) {
        case "fingerprint_needed": return qsTr("Fingerprint requested")
        case "fingerprint_enroll": return qsTr("Fingerprint enrolling")
        case "fingerprint_match": return qsTr("Fingerprint matched")
        case "fingerprint_fail": return qsTr("Fingerprint failed / retry")
        case "notification": return qsTr("Desktop notification")
        case "screen_locked": return qsTr("Screen locked")
        case "battery_low": return qsTr("Battery low")
        case "ac_charging": return qsTr("Charging (AC)")
        case "mic_muted": return qsTr("Microphone muted")
        default: return eventId
        }
    }

    function eventDescription(eventId) {
        switch (eventId) {
        case "fingerprint_needed": return qsTr("Active while sudo, polkit or lockscreen waits for your finger")
        case "fingerprint_enroll": return qsTr("Active while enrolling a new fingerprint")
        case "fingerprint_match": return qsTr("Short confirmation when your fingerprint is accepted")
        case "fingerprint_fail": return qsTr("Alert when a scan is rejected or needs a retry")
        case "notification": return qsTr("Brief pulse when triggered by desktop notifications")
        case "screen_locked": return qsTr("Active while the session is locked")
        case "battery_low": return qsTr("Active when discharging below 20%")
        case "ac_charging": return qsTr("Active while plugged in and charging")
        case "mic_muted": return qsTr("Active while the hardware microphone mute LED is on")
        default: return ""
        }
    }

    function noticeText() {
        switch (backend.statusKind) {
        case "saved_daemon": return qsTr("Saved and applied to daemon")
        case "saved": return qsTr("Saved to configuration")
        case "reverted": return qsTr("Reverted unsaved changes")
        case "reset": return qsTr("Defaults restored (save to apply)")
        case "tested": return qsTr("Preview running on hardware")
        case "simulated": return qsTr("Simulating event: %1").arg(eventTitle(backend.statusDetail))
        case "simulated_preview_only": return qsTr("Previewing in app (start daemon for hardware): %1").arg(eventTitle(backend.statusDetail))
        case "copied": return qsTr("udev install command copied to clipboard")
        case "permission_error": return qsTr("Cannot write LED: install udev rule")
        case "error": return qsTr("Error: %1").arg(backend.statusDetail)
        default: return ""
        }
    }

    Shortcut { sequence: "1"; enabled: !win.modalOpen; onActivated: backend.selectLed("power") }
    Shortcut { sequence: "2"; enabled: !win.modalOpen; onActivated: backend.selectLed("lid") }
    Shortcut { sequence: "Tab"; enabled: !win.modalOpen; onActivated: win.mode = win.mode === 0 ? 1 : 0 }
    Shortcut { sequence: "Space"; enabled: !win.modalOpen; onActivated: backend.testCurrentLed() }
    Shortcut { sequence: "Ctrl+S"; enabled: !win.modalOpen; onActivated: backend.save() }
    Shortcut { sequence: "Ctrl+R"; enabled: !win.modalOpen; onActivated: backend.refreshStatus() }
    Shortcut { sequence: "?"; onActivated: helpPopup.opened ? helpPopup.close() : helpPopup.open() }
    Shortcut { sequence: "Q"; enabled: !win.modalOpen; onActivated: Qt.quit() }

    Item {
        anchors.fill: parent
        LayoutMirroring.enabled: win.rightToLeft
        LayoutMirroring.childrenInherit: true

        RowLayout {
            anchors.fill: parent
            spacing: 0

            // Left sidebar: LEDs + daemon/hardware status.
            Rectangle {
                Layout.preferredWidth: 276
                Layout.fillHeight: true
                color: theme.colors.lighter_background || theme.background

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 16
                    spacing: 12

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8

                        Label {
                            Layout.fillWidth: true
                            text: "ThinkLED"
                            font.pixelSize: 20
                            font.weight: Font.DemiBold
                        }

                        ToolButton {
                            objectName: "helpButton"
                            text: "?"
                            Material.roundedScale: theme.radius
                            onClicked: helpPopup.open()
                        }
                    }

                    Label {
                        Layout.fillWidth: true
                        text: qsTr("Hardware LEDs")
                        font.pixelSize: 12
                        font.weight: Font.Medium
                        color: theme.colors.muted || theme.foreground
                    }

                    Repeater {
                        model: backend.leds

                        Rectangle {
                            required property var modelData
                            readonly property bool selected: backend.selectedLed === modelData.id
                            readonly property double level: modelData.id === "lid" ? backend.lidPreviewLevel : backend.powerPreviewLevel
                            readonly property color dotColor: modelData.supportsColor ? modelData.idleColor : (modelData.hardwareColor === "red" ? "#FF2020" : "#FFFFFF")

                            objectName: "ledItem_" + modelData.id
                            Layout.fillWidth: true
                            Layout.preferredHeight: 74
                            radius: Math.min(8, theme.radius)
                            color: selected ? theme.colors.selection : "transparent"
                            border.width: selected ? 1 : 0
                            border.color: theme.accent

                            RowLayout {
                                anchors.fill: parent
                                anchors.margins: 12
                                spacing: 12

                                // Animated live LED preview indicator.
                                Rectangle {
                                    Layout.preferredWidth: 28
                                    Layout.preferredHeight: 28
                                    radius: 14
                                    color: theme.background
                                    border.width: 2
                                    border.color: theme.colors.selection

                                    Rectangle {
                                        anchors.centerIn: parent
                                        width: 16
                                        height: 16
                                        radius: 8
                                        color: dotColor
                                        opacity: Math.max(0.12, level)
                                    }
                                }

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 2

                                    Label {
                                        Layout.fillWidth: true
                                        text: win.ledTitle(modelData.id)
                                        font.pixelSize: 14
                                        font.weight: Font.Medium
                                        elide: Text.ElideRight
                                    }

                                    Label {
                                        Layout.fillWidth: true
                                        text: win.animationLabel(modelData.idleAnimation) + " · " + qsTr("%Ln events", "", modelData.enabledEventCount)
                                        font.pixelSize: 12
                                        color: selected ? theme.foreground : (theme.colors.muted || theme.foreground)
                                        opacity: selected ? 0.8 : 1.0
                                        elide: Text.ElideRight
                                    }
                                }
                            }

                            MouseArea {
                                anchors.fill: parent
                                onClicked: backend.selectLed(modelData.id)
                            }
                        }
                    }

                    Item { Layout.fillHeight: true }

                    // Hardware permission warning when udev rule is missing.
                    Rectangle {
                        visible: backend.needsUdevSetup
                        Layout.fillWidth: true
                        Layout.preferredHeight: udevCol.implicitHeight + 20
                        radius: Math.min(6, theme.radius)
                        color: theme.background
                        border.width: 1
                        border.color: theme.colors.yellow || theme.accent

                        ColumnLayout {
                            id: udevCol
                            anchors.fill: parent
                            anchors.margins: 10
                            spacing: 6

                            Label {
                                Layout.fillWidth: true
                                text: qsTr("LEDs are read-only")
                                font.pixelSize: 12
                                font.weight: Font.DemiBold
                                color: theme.colors.yellow || theme.accent
                            }
                            Label {
                                Layout.fillWidth: true
                                text: qsTr("Install the udev rule to let ThinkLED control sysfs LEDs without root.")
                                font.pixelSize: 11
                                wrapMode: Text.Wrap
                                color: theme.colors.muted || theme.foreground
                            }
                            Button {
                                Layout.fillWidth: true
                                text: qsTr("Copy udev command")
                                Material.roundedScale: theme.radius
                                onClicked: backend.copyUdevCommand()
                            }
                        }
                    }

                    // Daemon status card.
                    Rectangle {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 54
                        radius: Math.min(6, theme.radius)
                        color: theme.background
                        border.width: 1
                        border.color: theme.colors.selection

                        RowLayout {
                            anchors.fill: parent
                            anchors.margins: 10
                            spacing: 8

                            Rectangle {
                                Layout.preferredWidth: 10
                                Layout.preferredHeight: 10
                                radius: 5
                                color: backend.daemonRunning ? (theme.colors.green || "#00E676") : (theme.colors.red || "#FF5252")
                            }

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 1
                                Label {
                                    Layout.fillWidth: true
                                    text: backend.daemonRunning ? qsTr("Daemon active") : qsTr("Daemon stopped")
                                    font.pixelSize: 12
                                    font.weight: Font.Medium
                                    elide: Text.ElideRight
                                }
                                Label {
                                    Layout.fillWidth: true
                                    text: "thinkled.service"
                                    font.pixelSize: 11
                                    color: theme.colors.muted || theme.foreground
                                    elide: Text.ElideRight
                                }
                            }
                        }
                    }
                }
            }

            // Right detail pane.
            ColumnLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 0

                // Header bar.
                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 82
                    color: theme.background

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 24
                        anchors.rightMargin: 24
                        spacing: 12

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2

                            Label {
                                objectName: "ledHeaderTitle"
                                Layout.fillWidth: true
                                text: win.ledTitle(backend.selectedLed)
                                font.pixelSize: 22
                                font.weight: Font.DemiBold
                                elide: Text.ElideRight
                            }

                            Label {
                                Layout.fillWidth: true
                                text: backend.currentLed.sysfsName + " · " + win.hardwareColorLabel(backend.currentLed.hardwareColor)
                                font.pixelSize: 12
                                color: theme.colors.muted || theme.foreground
                                elide: Text.ElideRight
                            }
                        }

                        Button {
                            objectName: "testButton"
                            text: qsTr("Test LED")
                            Material.roundedScale: theme.radius
                            onClicked: backend.testCurrentLed()
                        }

                        Button {
                            id: saveButton
                            objectName: "saveButton"
                            highlighted: true
                            enabled: backend.dirty
                            Material.roundedScale: theme.radius
                            onClicked: backend.save()
                            contentItem: Label {
                                text: qsTr("Save")
                                color: saveButton.enabled ? theme.accentForeground : theme.foreground
                                opacity: saveButton.enabled ? 1.0 : 0.45
                                horizontalAlignment: Text.AlignHCenter
                                verticalAlignment: Text.AlignVCenter
                                font.weight: Font.Medium
                            }
                        }
                    }
                }

                // Mode tabs: Default vs Events.
                RowLayout {
                    Layout.fillWidth: true
                    Layout.leftMargin: 24
                    Layout.rightMargin: 24
                    Layout.bottomMargin: 8
                    spacing: 8

                    Button {
                        id: tabDefaultBtn
                        objectName: "tabDefault"
                        text: qsTr("Default state")
                        highlighted: win.mode === 0
                        Material.roundedScale: theme.radius
                        onClicked: win.mode = 0
                        contentItem: Label {
                            text: tabDefaultBtn.text
                            color: win.mode === 0 ? theme.accentForeground : theme.foreground
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                        }
                    }

                    Button {
                        id: tabEventsBtn
                        objectName: "tabEvents"
                        text: qsTr("Events")
                        highlighted: win.mode === 1
                        Material.roundedScale: theme.radius
                        onClicked: win.mode = 1
                        contentItem: Label {
                            text: tabEventsBtn.text
                            color: win.mode === 1 ? theme.accentForeground : theme.foreground
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                        }
                    }

                    Item { Layout.fillWidth: true }

                    Button {
                        text: qsTr("Defaults")
                        flat: true
                        Material.roundedScale: theme.radius
                        onClicked: backend.resetDefaults()
                    }
                }

                // Content stack.
                StackLayout {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    currentIndex: win.mode

                    // Page 0: Default (idle) LED configuration.
                    Item {
                        Flickable {
                            anchors.fill: parent
                            anchors.leftMargin: 24
                            anchors.rightMargin: 24
                            anchors.topMargin: 8
                            anchors.bottomMargin: 16
                            contentWidth: width
                            contentHeight: defaultCol.implicitHeight
                            clip: true

                            ColumnLayout {
                                id: defaultCol
                                width: parent.width
                                spacing: 16

                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 12

                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        spacing: 2
                                        Label {
                                            Layout.fillWidth: true
                                            text: qsTr("Enable LED when idle")
                                            font.pixelSize: 15
                                            font.weight: Font.Medium
                                        }
                                        Label {
                                            Layout.fillWidth: true
                                            text: win.ledSubtitle(backend.selectedLed)
                                            font.pixelSize: 12
                                            color: theme.colors.muted || theme.foreground
                                            wrapMode: Text.Wrap
                                        }
                                    }

                                    Switch {
                                        objectName: "idleEnabledSwitch"
                                        checked: backend.idleEffect.enabled
                                        onToggled: backend.setIdleProperty("enabled", checked)
                                    }
                                }

                                // Animation selector.
                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 8

                                    Label {
                                        Layout.fillWidth: true
                                        text: qsTr("Animation")
                                        font.pixelSize: 13
                                        font.weight: Font.Medium
                                    }

                                    Flow {
                                        Layout.fillWidth: true
                                        spacing: 8

                                        Repeater {
                                            model: win.animationOptions
                                            Button {
                                                required property var modelData
                                                readonly property bool active: backend.idleEffect.animation === modelData.id
                                                objectName: "anim_" + modelData.id
                                                highlighted: active
                                                Material.roundedScale: theme.radius
                                                onClicked: backend.setIdleProperty("animation", modelData.id)
                                                contentItem: Label {
                                                    text: modelData.label
                                                    color: active ? theme.accentForeground : theme.foreground
                                                    horizontalAlignment: Text.AlignHCenter
                                                    verticalAlignment: Text.AlignVCenter
                                                }
                                            }
                                        }
                                    }
                                }

                                // Intensity slider.
                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 4

                                    RowLayout {
                                        Layout.fillWidth: true
                                        Label {
                                            Layout.fillWidth: true
                                            text: qsTr("Intensity")
                                            font.pixelSize: 13
                                            font.weight: Font.Medium
                                        }
                                        Label {
                                            text: backend.idleEffect.intensity + "%"
                                            font.pixelSize: 13
                                            color: theme.colors.muted || theme.foreground
                                        }
                                    }

                                    Slider {
                                        objectName: "intensitySlider"
                                        Layout.fillWidth: true
                                        from: 0
                                        to: 100
                                        stepSize: 5
                                        value: backend.idleEffect.intensity
                                        onMoved: backend.setIdleProperty("intensity", Math.round(value))
                                    }

                                    Label {
                                        visible: !backend.currentLed.supportsHardwareDimming
                                        Layout.fillWidth: true
                                        text: qsTr("ThinkPad EC LEDs are binary on/off: intensity adjusts animation duty cycle.")
                                        font.pixelSize: 11
                                        wrapMode: Text.Wrap
                                        color: theme.colors.muted || theme.foreground
                                    }
                                }

                                // Speed slider.
                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 4

                                    RowLayout {
                                        Layout.fillWidth: true
                                        Label {
                                            Layout.fillWidth: true
                                            text: qsTr("Animation speed")
                                            font.pixelSize: 13
                                            font.weight: Font.Medium
                                        }
                                        Label {
                                            text: qsTr("%1 ms").arg(backend.idleEffect.speedMs)
                                            font.pixelSize: 13
                                            color: theme.colors.muted || theme.foreground
                                        }
                                    }

                                    Slider {
                                        objectName: "speedSlider"
                                        Layout.fillWidth: true
                                        from: 100
                                        to: 2000
                                        stepSize: 50
                                        value: backend.idleEffect.speedMs
                                        onMoved: backend.setIdleProperty("speedMs", Math.round(value))
                                    }
                                }

                                // Color swatches.
                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 8

                                    Label {
                                        Layout.fillWidth: true
                                        text: qsTr("Color")
                                        font.pixelSize: 13
                                        font.weight: Font.Medium
                                    }

                                    RowLayout {
                                        Layout.fillWidth: true
                                        spacing: 10

                                        Repeater {
                                            model: win.colorSwatches
                                            Rectangle {
                                                required property var modelData
                                                readonly property bool chosen: backend.idleEffect.color === modelData.hex
                                                Layout.preferredWidth: 32
                                                Layout.preferredHeight: 32
                                                radius: 16
                                                color: modelData.hex
                                                border.width: chosen ? 3 : 1
                                                border.color: chosen ? theme.accent : theme.colors.selection

                                                MouseArea {
                                                    anchors.fill: parent
                                                    onClicked: backend.setIdleProperty("color", modelData.hex)
                                                }
                                            }
                                        }

                                        Item { Layout.fillWidth: true }
                                    }

                                    Label {
                                        visible: !backend.currentLed.supportsColor
                                        Layout.fillWidth: true
                                        text: qsTr("Physical LED is monochrome (%1). Color applies automatically on multicolor hardware.").arg(win.hardwareColorLabel(backend.currentLed.hardwareColor))
                                        font.pixelSize: 11
                                        wrapMode: Text.Wrap
                                        color: theme.colors.muted || theme.foreground
                                    }
                                }
                            }
                        }
                    }

                    // Page 1: Event rules list.
                    Item {
                        ListView {
                            id: eventsList
                            objectName: "eventsList"
                            anchors.fill: parent
                            anchors.leftMargin: 24
                            anchors.rightMargin: 24
                            anchors.topMargin: 8
                            anchors.bottomMargin: 16
                            spacing: 10
                            clip: true
                            model: backend.eventRules

                            delegate: Rectangle {
                                required property var modelData
                                width: ListView.view.width
                                height: eventCardCol.implicitHeight + 24
                                radius: Math.min(8, theme.radius)
                                color: theme.colors.lighter_background || theme.background
                                border.width: modelData.enabled ? 1 : 0
                                border.color: theme.colors.selection

                                ColumnLayout {
                                    id: eventCardCol
                                    anchors.fill: parent
                                    anchors.margins: 12
                                    spacing: 8

                                    RowLayout {
                                        Layout.fillWidth: true
                                        spacing: 10

                                        ColumnLayout {
                                            Layout.fillWidth: true
                                            spacing: 2

                                            Label {
                                                Layout.fillWidth: true
                                                text: win.eventTitle(modelData.id)
                                                font.pixelSize: 14
                                                font.weight: Font.Medium
                                                elide: Text.ElideRight
                                            }
                                            Label {
                                                Layout.fillWidth: true
                                                text: win.eventDescription(modelData.id)
                                                font.pixelSize: 11
                                                wrapMode: Text.Wrap
                                                color: theme.colors.muted || theme.foreground
                                            }
                                        }

                                        Button {
                                            text: qsTr("Simulate")
                                            flat: true
                                            Material.roundedScale: theme.radius
                                            onClicked: backend.simulateEvent(modelData.id)
                                        }

                                        Switch {
                                            checked: modelData.enabled
                                            onToggled: backend.setEventProperty(modelData.id, "enabled", checked)
                                        }
                                    }

                                    RowLayout {
                                        visible: modelData.enabled
                                        Layout.fillWidth: true
                                        spacing: 12

                                        ComboBox {
                                            Layout.preferredWidth: 165
                                            model: win.animationOptions
                                            textRole: "label"
                                            currentIndex: win.animationIndex(modelData.animation)
                                            Material.roundedScale: theme.radius
                                            onActivated: function(idx) {
                                                backend.setEventProperty(modelData.id, "animation", win.animationOptions[idx].id)
                                            }
                                        }

                                        Label {
                                            text: qsTr("Intensity")
                                            font.pixelSize: 12
                                            color: theme.colors.muted || theme.foreground
                                        }

                                        Slider {
                                            Layout.fillWidth: true
                                            from: 0
                                            to: 100
                                            stepSize: 10
                                            value: modelData.intensity
                                            onMoved: backend.setEventProperty(modelData.id, "intensity", Math.round(value))
                                        }

                                        Label {
                                            Layout.preferredWidth: 36
                                            text: modelData.intensity + "%"
                                            font.pixelSize: 12
                                            horizontalAlignment: Text.AlignRight
                                        }

                                        Row {
                                            spacing: 4
                                            Repeater {
                                                model: win.colorSwatches
                                                Rectangle {
                                                    required property var modelData
                                                    readonly property var eventRow: eventCardCol.parent.modelData
                                                    readonly property bool chosen: eventRow.color === modelData.hex
                                                    width: 18
                                                    height: 18
                                                    radius: 9
                                                    color: modelData.hex
                                                    border.width: chosen ? 2 : 1
                                                    border.color: chosen ? theme.accent : theme.colors.selection

                                                    MouseArea {
                                                        anchors.fill: parent
                                                        onClicked: backend.setEventProperty(eventRow.id, "color", modelData.hex)
                                                    }
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }

                // Bottom status bar.
                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 36
                    color: theme.colors.lighter_background || theme.background

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 24
                        anchors.rightMargin: 24
                        spacing: 12

                        Label {
                            objectName: "statusLabel"
                            Layout.fillWidth: true
                            text: win.noticeText() !== "" ? win.noticeText()
                                  : (backend.dirty ? qsTr("Unsaved changes — press Ctrl+S to apply") : qsTr("Ready · Press ? for shortcuts"))
                            font.pixelSize: 12
                            color: theme.colors.muted || theme.foreground
                            elide: Text.ElideRight
                        }

                        Button {
                            visible: backend.dirty
                            text: qsTr("Revert")
                            flat: true
                            Material.roundedScale: theme.radius
                            onClicked: backend.revert()
                        }
                    }
                }
            }
        }
    }

    Popup {
        id: helpPopup
        objectName: "help"
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        padding: 24
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        Material.roundedScale: theme.radius

        background: Rectangle {
            color: theme.background
            border.color: theme.colors.selection
            radius: theme.radius
        }

        contentItem: ColumnLayout {
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true
            spacing: 10
            implicitWidth: 340

            Label {
                Layout.fillWidth: true
                text: qsTr("Keyboard shortcuts")
                font.pixelSize: 18
                font.weight: Font.DemiBold
            }

            GridLayout {
                Layout.fillWidth: true
                columns: 2
                columnSpacing: 16
                rowSpacing: 6

                Label { text: "1 / 2"; font.weight: Font.Medium; color: theme.accent }
                Label { Layout.fillWidth: true; text: qsTr("Switch between Fingerprint and Lid LED") }

                Label { text: "Tab"; font.weight: Font.Medium; color: theme.accent }
                Label { Layout.fillWidth: true; text: qsTr("Switch between Default and Events") }

                Label { text: "Space"; font.weight: Font.Medium; color: theme.accent }
                Label { Layout.fillWidth: true; text: qsTr("Test selected LED on hardware") }

                Label { text: "Ctrl+S"; font.weight: Font.Medium; color: theme.accent }
                Label { Layout.fillWidth: true; text: qsTr("Save and apply to daemon") }

                Label { text: "Ctrl+R"; font.weight: Font.Medium; color: theme.accent }
                Label { Layout.fillWidth: true; text: qsTr("Refresh hardware and daemon status") }

                Label { text: "?"; font.weight: Font.Medium; color: theme.accent }
                Label { Layout.fillWidth: true; text: qsTr("Show or hide this help") }

                Label { text: "Q"; font.weight: Font.Medium; color: theme.accent }
                Label { Layout.fillWidth: true; text: qsTr("Quit") }
            }
        }
    }
}
