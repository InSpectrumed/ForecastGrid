import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ApplicationWindow {
    width: 1500
    height: 900
    visible: true
    title: "Forecast Grid"

    Item {
        id: rootController
        objectName: "rootController"
        property string selectedForecastTime: ""
        property int timeChangeTrigger: 0
        // Властивість для зворотної синхронізації шкали від карт Windy
        property string externalForecastTime: ""
        property int externalTimeTrigger: 0
    }

    // Компонент однієї комірки браузера
    component BrowserCell: ColumnLayout {
        id: cellRoot
        property string paneName: ""
        property string inputName: ""
        property string initialUrl: ""
        spacing: 0

        RowLayout {
            Layout.fillWidth: true
            Layout.margins: 3
            spacing: 4

            TextField {
                id: urlField
                objectName: cellRoot.inputName
                Layout.fillWidth: true
                implicitHeight: 14
                text: cellRoot.initialUrl
                selectByMouse: true
                onAccepted: {
                    webArea.targetUrl = text
                    webArea.reloadCount++
                }
            }

            Button {
                text: "Оновити"
                implicitHeight: 14
                onClicked: {
                    webArea.targetUrl = urlField.text
                    webArea.reloadCount++
                }
            }
        }

        Item {
            id: webArea
            objectName: cellRoot.paneName
            Layout.fillWidth: true
            Layout.fillHeight: true
            property string targetUrl: urlField.text
            property int reloadCount: 0
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // ================= СІТКА 2x2 ДЛЯ ЧОТИРЬОХ САЙТІВ =================
        GridLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            columns: 2
            rows: 2
            columnSpacing: 2
            rowSpacing: 2

            BrowserCell {
                Layout.fillWidth: true
                Layout.fillHeight: true
                paneName: "pane1"
                inputName: "input1"
                initialUrl: "https://windy.com"
            }

            BrowserCell {
                Layout.fillWidth: true
                Layout.fillHeight: true
                paneName: "pane2"
                inputName: "input2"
                initialUrl: "https://windy.com"
            }

            BrowserCell {
                Layout.fillWidth: true
                Layout.fillHeight: true
                paneName: "pane3"
                inputName: "input3"
                initialUrl: "https://windy.com"
            }

            BrowserCell {
                Layout.fillWidth: true
                Layout.fillHeight: true
                paneName: "pane4"
                inputName: "input4"
                initialUrl: "https://windy.com"
            }
        }

        // ================= КОМПАКТНА ЧАСОВА ПАНЕЛЬ =================
        Rectangle {
            id: timelinePanel
            Layout.fillWidth: true
            height: 36
            color: "#1e2229"
            border.color: "#333942"
            border.width: 1

            property date startDate: {
                let d = new Date()
                d.setDate(d.getDate() - 1)
                d.setHours(0, 0, 0, 0)
                return d
            }
            property int totalHours: 168
            property int currentHourOffset: {
                let now = new Date()
                let diff = Math.floor((now.getTime() - startDate.getTime()) / 3600000)
                return Math.max(0, Math.min(167, diff))
            }

            function formatWindyTime(offsetHours) {
                let d = new Date(startDate.getTime() + offsetHours * 3600000)
                let yyyy = d.getFullYear()
                let mm = String(d.getMonth() + 1).padStart(2, '0')
                let dd = String(d.getDate()).padStart(2, '0')
                let hh = String(d.getHours()).padStart(2, '0')
                return yyyy + "-" + mm + "-" + dd + "-" + hh
            }

            function formatDisplayTime(offsetHours) {
                let d = new Date(startDate.getTime() + offsetHours * 3600000)
                let dd = String(d.getDate()).padStart(2, '0')
                let mm = String(d.getMonth() + 1).padStart(2, '0')
                let hh = String(d.getHours()).padStart(2, '0')
                return dd + "." + mm + " " + hh + ":00"
            }

            function formatDayLabel(dayIndex) {
                let d = new Date(startDate.getTime() + dayIndex * 24 * 3600000)
                let days = ["Нд", "Пн", "Вт", "Ср", "Чт", "Пт", "Сб"]
                let dd = String(d.getDate()).padStart(2, '0')
                let mm = String(d.getMonth() + 1).padStart(2, '0')
                return days[d.getDay()] + " " + dd + "." + mm
            }

            function applyHourSelection(hourIndex) {
                currentHourOffset = Math.max(0, Math.min(totalHours - 1, hourIndex))
                rootController.selectedForecastTime = formatWindyTime(currentHourOffset)
                rootController.timeChangeTrigger++
            }

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 8
                anchors.rightMargin: 8
                anchors.topMargin: 4
                anchors.bottomMargin: 4
                spacing: 8

                Button {
                    text: "◀ -1г"
                    implicitHeight: 24
                    implicitWidth: 58
                    onClicked: timelinePanel.applyHourSelection(timelinePanel.currentHourOffset - 1)
                }

                Label {
                    text: timelinePanel.formatDisplayTime(timelinePanel.currentHourOffset)
                    color: "#ffcc00"
                    font.bold: true
                    font.pixelSize: 13
                    Layout.preferredWidth: 85
                    horizontalAlignment: Text.AlignHCenter
                }

                Button {
                    text: "+1г ▶"
                    implicitHeight: 24
                    implicitWidth: 58
                    onClicked: timelinePanel.applyHourSelection(timelinePanel.currentHourOffset + 1)
                }

                // Компактна інтерактивна шкала на 7 днів
                Item {
                    id: timelineTrack
                    Layout.fillWidth: true
                    Layout.fillHeight: true

                    Rectangle {
                        anchors.fill: parent
                        color: "#2a303c"
                        radius: 4
                    }

                    Repeater {
                        model: 7
                        Item {
                            x: (index * 24 / 168) * timelineTrack.width
                            width: (24 / 168) * timelineTrack.width
                            height: timelineTrack.height

                            Rectangle {
                                width: 1
                                height: parent.height
                                color: "#556070"
                            }

                            Label {
                                x: 5
                                y: 2
                                text: timelinePanel.formatDayLabel(index)
                                color: "#e0e6ed"
                                font.pixelSize: 10
                                font.bold: true
                            }

                            Repeater {
                                model: 8
                                Rectangle {
                                    x: (index / 8) * parent.width
                                    y: parent.height - 6
                                    width: 1
                                    height: index === 0 ? 10 : 5
                                    color: "#6b7788"
                                }
                            }
                        }
                    }

                    Rectangle {
                        id: timeCursor
                        x: (timelinePanel.currentHourOffset / 168) * timelineTrack.width
                        width: Math.max(4, timelineTrack.width / 168)
                        height: parent.height
                        color: "#ffcc00"
                        opacity: 0.85
                    }

                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor

                        function updateFromMouse(mouseX) {
                            let ratio = Math.max(0, Math.min(0.999, mouseX / width))
                            let selectedHour = Math.floor(ratio * 168)
                            timelinePanel.applyHourSelection(selectedHour)
                        }

                        onPressed: (mouse) => updateFromMouse(mouse.x)
                        onPositionChanged: (mouse) => {
                            if (pressed) updateFromMouse(mouse.x)
                        }
                    }
                }
            }
        }

    }
}
