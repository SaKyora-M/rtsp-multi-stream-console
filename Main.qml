import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs
import QtQuick.Window

ApplicationWindow {
    id: root
    width: 860
    height: 640
    minimumWidth: 800
    minimumHeight: 580
    visible: true
    title: qsTr("RTSP 多路推流控制台")
    color: "#1e1e1e"

    // ---------- 自定义组件 ----------
    component MyLabel: Label { color: "#ffffff"; font.pixelSize: 14 }

    component MyTextField: TextField {
        color: "#ffffff"
        placeholderTextColor: "#888888"
        selectByMouse: true
        background: Rectangle {
            implicitWidth: 200; implicitHeight: 30
            color: "#2d2d2d"; border.color: "#555555"; radius: 4
        }
        leftPadding: 8
        verticalAlignment: TextInput.AlignVCenter
    }

    component MyButton: Button {
        id: control
        contentItem: Text {
            text: control.text; font.pixelSize: 13; color: "#ffffff"
            horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
        }
        background: Rectangle {
            implicitWidth: 80; implicitHeight: 30
            color: control.pressed ? "#005a9e" : (control.hovered ? "#0078d7" : "#0063b1")
            radius: 4; opacity: control.enabled ? 1.0 : 0.5
        }
    }

    component MyComboBox: ComboBox {
        id: combo
        contentItem: Text {
            leftPadding: 8
            text: combo.displayText
            color: "#ffffff"; font.pixelSize: 13
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
        }
        indicator: Text {
            x: combo.width - width - 8
            y: (combo.height - height) / 2
            text: "▾"; color: "#aaaaaa"; font.pixelSize: 12
        }
        background: Rectangle {
            implicitWidth: 150; implicitHeight: 30
            color: "#2d2d2d"; border.color: "#555555"; radius: 4
        }
        delegate: ItemDelegate {
            required property string modelData
            required property int index
            width: combo.width
            contentItem: Text {
                leftPadding: 8
                text: modelData
                color: "#ffffff"; font.pixelSize: 13
                verticalAlignment: Text.AlignVCenter
            }
            highlighted: combo.highlightedIndex === index
            background: Rectangle { color: highlighted ? "#0078d7" : "#2d2d2d" }
        }
        popup: Popup {
            y: combo.height + 2
            width: combo.width
            padding: 1
            background: Rectangle { color: "#2d2d2d"; border.color: "#555555"; radius: 4 }
            contentItem: ListView {
                clip: true
                implicitHeight: contentHeight
                model: combo.popup.visible ? combo.delegateModel : null
                currentIndex: combo.highlightedIndex
            }
        }
    }

    // ---------- 文件选择器 ----------
    FileDialog {
        id: mediamtxDialog
        title: "选择 mediamtx.exe"
        nameFilters: ["可执行文件 (*.exe)"]
        onAccepted: {
            const p = streamController.toLocalPath(selectedFile)
            streamController.mediamtxPath = p
            mediamtxPathInput.text = p
        }
    }
    FileDialog {
        id: ffmpegDialog
        title: "选择 ffmpeg.exe"
        nameFilters: ["可执行文件 (*.exe)"]
        onAccepted: {
            const p = streamController.toLocalPath(selectedFile)
            streamController.ffmpegPath = p
            ffmpegPathInput.text = p
        }
    }
    FileDialog {
        id: videoDialog
        title: "选择一个或多个视频文件"
        fileMode: FileDialog.OpenFiles
        nameFilters: ["视频文件 (*.mp4 *.mkv *.ts *.avi *.mov *.flv *.wmv *.m2ts)"]
        onAccepted: streamController.addVideos(selectedFiles)
    }

    // ---------- Toast 提示 ----------
    function showToast(msg) {
        toastText.text = msg
        toastBox.visible = true
        toastTimer.restart()
    }

    Rectangle {
        id: toastBox
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 28
        radius: 6
        color: "#333333"
        border.color: "#555555"
        width: toastText.implicitWidth + 28
        height: toastText.implicitHeight + 14
        visible: false
        Text {
            id: toastText
            anchors.centerIn: parent
            color: "#ffffff"; font.pixelSize: 13
        }
        Timer { id: toastTimer; interval: 2200; onTriggered: toastBox.visible = false }
    }

    // ---------- 主布局 ----------
    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 16
        spacing: 10

        // 路径配置
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            MyLabel { text: "mediamtx.exe:"; Layout.preferredWidth: 100 }
            MyTextField {
                id: mediamtxPathInput
                Layout.fillWidth: true
                text: streamController.mediamtxPath
                placeholderText: "例如 D:\\MediaMTX\\mediamtx.exe"
                onEditingFinished: streamController.mediamtxPath = text
            }
            MyButton { text: "浏览..."; onClicked: mediamtxDialog.open() }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            MyLabel { text: "ffmpeg.exe:"; Layout.preferredWidth: 100 }
            MyTextField {
                id: ffmpegPathInput
                Layout.fillWidth: true
                text: streamController.ffmpegPath
                placeholderText: "例如 D:\\FFmpeg\\bin\\ffmpeg.exe"
                onEditingFinished: streamController.ffmpegPath = text
            }
            MyButton { text: "浏览..."; onClicked: ffmpegDialog.open() }
        }

        Rectangle { Layout.fillWidth: true; height: 1; color: "#444444" }

        // 工具栏
        RowLayout {
            Layout.fillWidth: true
            spacing: 10
            MyButton { text: "导入视频..."; onClicked: videoDialog.open() }
            MyButton {
                text: "全部开始"; implicitWidth: 100
                enabled: streamController.canStartAny
                onClicked: {
                    if (streamController.mediamtxPath === "" || streamController.ffmpegPath === "") {
                        showToast("请先填写 mediamtx / ffmpeg 路径")
                        return
                    }
                    streamController.startAll()
                }
            }
            MyButton {
                text: "全部停止"; implicitWidth: 100
                enabled: streamController.isAnyRunning
                onClicked: streamController.stopAll()
            }
            Item { Layout.fillWidth: true }
            MyLabel { text: "推流 IP:"; color: "#9a9a9a" }
            MyComboBox {
                id: ipCombo
                model: streamController.localIps
                // 持久化的 IP 未必在列表第一个,启动/刷新时同步一次选中项
                function syncToSelected() {
                    const i = streamController.localIps.indexOf(streamController.selectedIp)
                    if (i >= 0)
                        currentIndex = i
                }
                Component.onCompleted: syncToSelected()
                onCountChanged: syncToSelected()
                onActivated: (index) => streamController.selectedIp = currentText
            }
        }

        // 视频流列表
        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            color: "#111111"
            border.color: "#444444"; border.width: 1; radius: 4

            ListView {
                id: streamList
                anchors.fill: parent
                anchors.margins: 4
                clip: true
                spacing: 2
                model: streamController.streamModel
                ScrollBar.vertical: ScrollBar { }

                // 状态码: 0 空闲 / 1 等待服务 / 2 启动中 / 3 推流中 / 4 停止中 / 5 错误
                delegate: Rectangle {
                    id: streamRow

                    required property int index
                    required property string name
                    required property string filePath
                    required property string streamKey
                    required property int stateCode
                    required property string stateText
                    required property string stats
                    required property string error
                    required property bool canStart
                    required property bool isActive

                    width: streamList.width
                    height: 68
                    radius: 4
                    color: rowHover.hovered ? "#232323" : "#161616"

                    HoverHandler { id: rowHover }
                    ToolTip {
                        visible: rowHover.hovered && (streamRow.error !== "" || streamRow.filePath !== "")
                        delay: 400
                        text: streamRow.filePath + (streamRow.error !== "" ? ("\n" + streamRow.error) : "")
                    }

                    RowLayout {
                        anchors.fill: parent
                        anchors.margins: 8
                        spacing: 10

                        // 状态圆点
                        Rectangle {
                            Layout.alignment: Qt.AlignVCenter
                            width: 12; height: 12; radius: 6
                            color: ["#888888", "#d9a300", "#4fc1ff", "#2ecc40", "#d9a300", "#ff4d4d"][streamRow.stateCode]
                        }

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 8
                                MyLabel {
                                    Layout.fillWidth: true
                                    text: streamRow.name
                                    font.bold: true
                                    elide: Text.ElideMiddle
                                }
                                MyLabel {
                                    visible: streamRow.stateCode === 5 && streamRow.error !== ""
                                    Layout.maximumWidth: 280
                                    text: streamRow.error
                                    color: "#ff6b68"; font.pixelSize: 12
                                    elide: Text.ElideMiddle
                                }
                                MyLabel {
                                    visible: streamRow.stats !== ""
                                    text: streamRow.stats
                                    color: "#3fb950"
                                    font.family: "Consolas"; font.pixelSize: 12
                                }
                                MyLabel {
                                    text: streamRow.stateText
                                    color: ["#888888", "#d9a300", "#4fc1ff", "#2ecc40", "#d9a300", "#ff4d4d"][streamRow.stateCode]
                                    font.pixelSize: 12
                                }
                            }

                            MyLabel {
                                Layout.fillWidth: true
                                text: "rtsp://" + streamController.selectedIp + ":8554/" + streamRow.streamKey
                                color: "#56b6c2"
                                font.family: "Consolas"; font.pixelSize: 12
                                elide: Text.ElideMiddle
                            }
                        }

                        // 行内操作按钮
                        ColumnLayout {
                            Layout.alignment: Qt.AlignVCenter
                            spacing: 4
                            MyButton {
                                text: streamRow.canStart ? "启动" : "停止"
                                implicitWidth: 64; implicitHeight: 26
                                enabled: streamRow.stateCode !== 4
                                onClicked: streamRow.canStart
                                    ? streamController.startStream(streamRow.index)
                                    : streamController.stopStream(streamRow.index)
                            }
                            RowLayout {
                                spacing: 4
                                MyButton {
                                    text: "复制地址"; implicitWidth: 70; implicitHeight: 26
                                    onClicked: {
                                        streamController.copyToClipboard(
                                            "rtsp://" + streamController.selectedIp
                                            + ":8554/" + streamRow.streamKey)
                                        showToast(streamRow.stateCode === 3
                                            ? "已复制 [" + streamRow.streamKey + "] 的推流地址"
                                            : "[" + streamRow.streamKey + "] 还没在推流，地址已复制但暂时访问不了")
                                    }
                                }
                                MyButton {
                                    text: "移除"; implicitWidth: 54; implicitHeight: 26
                                    onClicked: streamController.removeStream(streamRow.index)
                                }
                            }
                        }
                    }
                }

                // 空列表提示
                Text {
                    anchors.centerIn: parent
                    visible: streamList.count === 0
                    text: "尚未导入视频\n点击上方「导入视频...」选择一个或多个视频文件"
                    color: "#777777"
                    horizontalAlignment: Text.AlignHCenter
                    font.pixelSize: 14
                    lineHeight: 1.4
                }
            }
        }

        // 汇总 + 批量复制
        RowLayout {
            Layout.fillWidth: true
            MyLabel {
                text: streamController.summaryText
                color: "#9a9a9a"; font.pixelSize: 12
            }
            Item { Layout.fillWidth: true }
            MyButton {
                text: "复制全部地址"; implicitWidth: 110
                enabled: streamController.isAnyRunning
                onClicked: {
                    const n = streamController.copyAllUrls()
                    showToast(n > 0
                        ? ("已复制 " + n + " 条推流地址")
                        : "还没有状态为「推流中」的地址，启动中的请稍等一两秒")
                }
            }
        }

        // 日志区(后端环形缓冲,最多 300 行,内存恒定)
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 140
            color: "#111111"
            border.color: "#444444"; border.width: 1; radius: 4

            ListView {
                id: logView
                anchors.fill: parent
                anchors.margins: 5
                clip: true
                spacing: 1
                model: streamController.logModel
                ScrollBar.vertical: ScrollBar { }

                delegate: Text {
                    id: logLineDelegate
                    required property string message
                    required property bool isError
                    width: logView.width
                    text: message
                    color: isError ? "#ff6b68" : "#3fb950"
                    font.family: "Consolas"; font.pixelSize: 12
                    wrapMode: Text.WrapAnywhere
                }

                onCountChanged: Qt.callLater(positionViewAtEnd)

                Text {
                    anchors.centerIn: parent
                    visible: logView.count === 0
                    text: "运行日志将在这里显示"
                    color: "#666666"; font.pixelSize: 12
                }
            }
        }
    }
}
