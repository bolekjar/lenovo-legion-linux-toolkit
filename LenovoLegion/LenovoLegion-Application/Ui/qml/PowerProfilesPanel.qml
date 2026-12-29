// SPDX-License-Identifier: GPL-2.0
// Power profiles always visible next to the tabs (stretched to the bottom), the data of PowerProfileControl in
// verticalLayout_PowerProfiles of ToolBarHomeWidget: the active profile, a card per profile with its color,
// Custom - Toggle Fn+Q at the bottom, written immediately
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import LenovoLegion.Ui 1.0

Section {
    id: panel

    title: "Power Profiles"
    titleIcon: "qrc:/images/icons/LenovoLegionIco.png"   // controlled by the Lenovo Legion kernel driver

    // Cards in the middle of the stretched panel
    stretchContent: true

    // Outside of a SettingsPage: font of the theme
    font.pixelSize: theme.fontPixelSize

    source: DataSource {
        id: power

        dataType: "POWER_PROFILE"
        autoApply: true
    }

    // Without the Lenovo driver (no data) grayed with the reason
    enabled: power.available

    Label {
        Layout.fillWidth: true

        visible: !power.available
        text: power.moduleError.length > 0 ? power.moduleError : "Requires the Lenovo Legion kernel driver"
        color: theme.modified
        font.bold: true
        wrapMode: Text.Wrap
        horizontalAlignment: Text.AlignHCenter
    }

    // Profile shown (thermal mode, value_from) and the allowed profiles with their colors ((legion.ui.value_color))
    readonly property FieldModel profile:  (power.field("current_value", power.revision))
    readonly property var        choices:  profile !== null ? profile.choices : []
    readonly property var        active:   {
        for (const choice of choices)
            if (profile.value === choice.value)
                return choice

        return null
    }

    // Without the full power adapter (the battery, USB-C, a low wattage adapter) the profiles which need it
    // (Performance, Custom, Extreme) are grayed: the firmware would set Balanced, the daemon does not set them
    readonly property var        acRequired: power.repeatedValues("ac_required_profiles", power.revision)

    // The power source (Battery.power_source: 2 USB-C, 3 low wattage adapter), the title of the grayed profiles
    DataSource { id: battery; dataType: "BATTERY" }

    readonly property int        powerSource: Number(battery.value("power_source", battery.revision) ?? 0)

    function profileColor(choice) {
        return choice !== null && choice.color !== undefined ? choice.color : theme.accent
    }

    // Active profile in a large font with its color mark
    // (Item over the whole width: a layout without a stretched child would keep its width and stay on the left)
    Item {
        Layout.fillWidth: true
        Layout.topMargin: 4
        implicitHeight: activeColumn.implicitHeight
        visible: power.available && panel.active !== null

        ColumnLayout {
            id: activeColumn

            anchors.horizontalCenter: parent.horizontalCenter
            spacing: 2

            Label {
                Layout.alignment: Qt.AlignHCenter
                text: "Active profile"
                color: panel.enabled ? theme.text : theme.disabledText
                opacity: 0.7
            }

            Row {
                Layout.alignment: Qt.AlignHCenter
                spacing: 8

                Rectangle {
                    anchors.verticalCenter: parent.verticalCenter
                    width: 12
                    height: 12
                    radius: 6
                    color: panel.profileColor(panel.active)
                    border.width: 1
                    border.color: theme.groupBorder
                }

                Label {
                    text: panel.active !== null ? panel.active.text : ""
                    font.bold: true
                    font.pixelSize: theme.fontPixelSize + 5
                    color: panel.enabled ? theme.text : theme.disabledText
                }
            }
        }
    }

    // Cards in the middle of the stretched panel
    Item { Layout.fillHeight: true }

    // One card per profile over the whole width: color bar of the profile, the active one in the accent of the theme,
    // a click anywhere on the card switches the profile (written immediately)
    Repeater {
        model: panel.choices

        delegate: AbstractButton {
            id: card

            required property var modelData

            readonly property bool selected: panel.active !== null && panel.active.value === modelData.value
            readonly property bool needsAc: panel.acRequired.indexOf(modelData.value) >= 0

            Layout.fillWidth: true
            implicitHeight: 40
            hoverEnabled: true
            enabled: panel.profile !== null && !panel.profile.readonly && !needsAc

            // A disabled item gets no hover: the tool tip of a grayed card by a handler
            HoverHandler {
                id: cardHover
            }

            ThemedToolTip {
                visible: card.needsAc && cardHover.hovered
                delay: 500
                text: "Needs the full power adapter"
            }

            onClicked: if (!selected) panel.profile.value = modelData.value

            background: Rectangle {
                radius: theme.radius
                color: !card.enabled ? theme.disabledBackground
                     : card.selected ? theme.accent
                     : card.hovered ? theme.itemHoverBackground : theme.base
                gradient: card.enabled && card.selected && theme.styled ? selectedGradient : null
                border.width: theme.styled ? 2 : 1
                border.color: !card.enabled ? theme.disabledBackground
                            : card.selected || card.hovered ? theme.accentHover : theme.groupBorder

                Gradient {
                    id: selectedGradient

                    orientation: Gradient.Horizontal
                    GradientStop { position: 0.0; color: theme.accent }
                    GradientStop { position: 1.0; color: theme.accentHover }
                }

                // Color of the profile (PowerProfileControl.ui)
                Rectangle {
                    x: 6
                    anchors.verticalCenter: parent.verticalCenter
                    width: 6
                    height: parent.height - 14
                    radius: 3
                    color: panel.profileColor(card.modelData)
                    opacity: card.enabled ? 1.0 : 0.4
                    border.width: 1
                    border.color: Qt.rgba(1, 1, 1, 0.5)
                }
            }

            contentItem: Item {
                Label {
                    x: 20
                    anchors.verticalCenter: parent.verticalCenter
                    text: card.modelData.text
                    font.bold: card.selected
                    color: !card.enabled ? theme.disabledText
                         : card.selected ? theme.accentText
                         : card.hovered ? theme.itemHoverText : theme.text
                }

                Label {
                    anchors.right: parent.right
                    anchors.rightMargin: 10
                    anchors.verticalCenter: parent.verticalCenter
                    visible: card.selected
                    text: "✓"
                    font.bold: true
                    color: card.enabled ? theme.accentText : theme.disabledText
                }
            }
        }
    }

    // Grayed profiles: no full power adapter, in the style of a not available group (Section): icon in a circle,
    // title and the reason
    RowLayout {
        Layout.fillWidth: true
        Layout.topMargin: 4

        visible: power.available && panel.acRequired.length > 0
        spacing: 12

        Rectangle {
            Layout.alignment: Qt.AlignTop
            implicitWidth: 32
            implicitHeight: 32
            radius: 16
            color: "transparent"
            border.width: 1.5
            border.color: theme.disabledText

            TintedIcon {
                anchors.centerIn: parent
                width: 16
                height: 16
                source: "qrc:/ui/icons/plug-off.svg"
                color: theme.disabledText
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 2

            Label {
                Layout.fillWidth: true
                text: panel.powerSource === 2 ? "On USB-C power" : panel.powerSource === 3 ? "Low wattage adapter" : "On battery"
                font.bold: true
                color: theme.text
            }

            Label {
                Layout.fillWidth: true
                text: panel.powerSource === 2 || panel.powerSource === 3
                      ? "Grayed profiles need the full power adapter: the firmware runs in the battery mode now"
                      : "Grayed profiles need the full power adapter"
                color: theme.disabledText
                wrapMode: Text.Wrap
            }
        }
    }

    Item { Layout.fillHeight: true }

    // At the bottom, the label right of the switch (checkBox_customFnQ of PowerProfileControl)
    Field { source: power; path: "custom_fnq_enabled.current_value"; labelAfter: true }
}
