import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs
import QtQuick.Window

ApplicationWindow {
    width: 750
    height: 600
    visible: true
    title: qsTr("RTSP 推流控制工具")
    color: "#1e1e1e"

    // --- 自定义组件 ---
    component MyLabel: Label { color: "#ffffff"; font.pixelSize: 14 }

    component MyTextField: TextField {
        color: "#ffffff"
        placeholderTextColor: "#888888"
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
            text: control.text; font.pixelSize: 14; color: "#ffffff"
            horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
        }
        background: Rectangle {
            implicitWidth: 80; implicitHeight: 30
            color: control.pressed ? "#005a9e" : (control.hovered ? "#0078d7" : "#0063b1")
            radius: 4; opacity: control.enabled ? 1.0 : 0.5
        }
    }

    // --- 弹窗：展示推流地址 ---
    Dialog {
        id: urlDialog
        title: "推流成功"
        modal: true
        anchors.centerIn: parent
        width: 500
        background: Rectangle { color: "#2d2d2d"; radius: 6; border.color: "#555" }

        ColumnLayout {
            width: parent.width
            spacing: 15

            MyLabel { text: "请选择你的局域网 IP 并复制地址："; font.bold: true }

            Repeater {
                model: streamController.getLocalIps() // 从 C++ 获取 IP 列表
                delegate: RowLayout {
                    Layout.fillWidth: true
                    MyTextField {
                        text: "rtsp://" + modelData + ":8554/mystream"
                        readOnly: true
                        Layout.fillWidth: true
                    }
                    MyButton {
                        text: "复制"
                        implicitWidth: 60
                        onClicked: {
                            // 复制到剪贴板
                            textInputHelper.text = "rtsp://" + modelData + ":8554/mystream"
                            textInputHelper.selectAll()
                            textInputHelper.copy()
                            toastLabel.text = "已复制！"
                            toastLabel.visible = true
                            toastTimer.start()
                        }
                    }
                }
            }
            MyButton {
                text: "关闭"
                Layout.alignment: Qt.AlignRight
                onClicked: urlDialog.close()
            }
        }
    }

    // 隐藏的 TextEdit 专门用来操作剪贴板
    TextEdit { id: textInputHelper; visible: false }

    // 复制成功的提示
    Label {
        id: toastLabel
        text: "已复制！"
        color: "#00ff00"
        anchors.top: parent.top
        anchors.right: parent.right
        anchors.margins: 20
        visible: false
        font.pixelSize: 16
    }
    Timer { id: toastTimer; interval: 2000; onTriggered: toastLabel.visible = false }

    // --- 文件选择器 ---
    FileDialog { id: mediamtxDialog; title: "选择 mediamtx.exe"; nameFilters: ["可执行文件 (*.exe)"];
        onAccepted: {
            const p = streamController.toLocalPath(selectedFile)
            streamController.mediamtxPath = p
            mediamtxPathInput.text = p
        } }
    FileDialog { id: ffmpegDialog; title: "选择 ffmpeg.exe"; nameFilters: ["可执行文件 (*.exe)"];
        onAccepted: {
            const p = streamController.toLocalPath(selectedFile)
            streamController.ffmpegPath = p
            ffmpegPathInput.text = p
        } }
    FileDialog { id: videoDialog; title: "选择视频文件"; nameFilters: ["视频文件 (*.mp4 *.mkv *.ts *.avi)"];
        onAccepted: {
            const p = streamController.toLocalPath(selectedFile)
            streamController.videoPath = p
            videoPathInput.text = p
        } }

    // --- 主布局 ---
    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 20
        spacing: 15

        RowLayout {
            Layout.fillWidth: true
            MyLabel { text: "mediamtx.exe:"; Layout.preferredWidth: 100 }
            MyTextField {
                id: mediamtxPathInput; Layout.fillWidth: true
                text: streamController.mediamtxPath
                placeholderText: "例如 D:\\MediaMTX\\mediamtx.exe"
                onTextChanged: streamController.mediamtxPath = text
            }
            MyButton { text: "浏览..."; onClicked: mediamtxDialog.open() }
        }

        RowLayout {
            Layout.fillWidth: true
            MyLabel { text: "ffmpeg.exe:"; Layout.preferredWidth: 100 }
            MyTextField {
                id: ffmpegPathInput; Layout.fillWidth: true
                text: streamController.ffmpegPath
                placeholderText: "例如 D:\\FFmpeg\\bin\\ffmpeg.exe"
                onTextChanged: streamController.ffmpegPath = text
            }
            MyButton { text: "浏览..."; onClicked: ffmpegDialog.open() }
        }

        Rectangle { Layout.fillWidth: true; height: 1; color: "#444444" }

        RowLayout {
            Layout.fillWidth: true
            MyLabel { text: "视频文件:"; Layout.preferredWidth: 100 }
            MyTextField {
                id: videoPathInput; Layout.fillWidth: true
                text: streamController.videoPath
                placeholderText: "请选择要推流的视频文件"
                onTextChanged: streamController.videoPath = text
            }
            MyButton { text: "浏览..."; onClicked: videoDialog.open() }
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.alignment: Qt.AlignHCenter
            spacing: 30

            MyButton {
                text: "开始推流"; implicitWidth: 120
                enabled: !streamController.isRunning
                onClicked: {
                    if (mediamtxPathInput.text === "" || ffmpegPathInput.text === "" || videoPathInput.text === "") {
                        statusText.text = "错误：请确保所有路径都已填写！"
                        statusText.color = "red"
                        return
                    }
                    statusText.text = "启动中，请稍候..."
                    streamController.startStream(videoPathInput.text)
                }
            }

            MyButton {
                text: "一键关闭全部"; implicitWidth: 120
                enabled: streamController.isRunning
                onClicked: streamController.stopAll()
            }
        }

        // 单行进度栏：ffmpeg 的 frame= 进度只覆盖这一行，不进日志
        RowLayout {
            Layout.fillWidth: true
            MyLabel { text: "进度:"; color: "#888888" }
            MyLabel {
                id: progressLabel; text: "空闲"
                color: "#00ff00"; font.family: "Consolas"
                elide: Text.ElideRight; Layout.fillWidth: true
            }
        }

        // 日志区（内容有上限，超过 2 万字符裁剪到 1 万，防止长时间运行内存无限增长）
        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            color: "#111111"; border.color: "#444444"; border.width: 1; radius: 4

            TextArea {
                id: statusText; text: "等待操作..."
                anchors.fill: parent; anchors.margins: 5
                color: "#00ff00"; readOnly: true
                font.family: "Consolas"; font.pixelSize: 14
                wrapMode: TextArea.Wrap; background: null
                ScrollBar.vertical: ScrollBar { }
                // 始终滚动到底部
                onContentHeightChanged: contentY = Math.max(0, contentHeight - height)

                function appendLog(msg) {
                    append(msg)
                    if (length > 20000)
                        remove(0, length - 10000)
                }
            }
        }
    }

    // 监听 C++ 信号
    Connections {
        target: streamController

        function onStatusMessage(msg) {
            statusText.color = "#ffffff"
            statusText.appendLog(msg)

            // 启停时复位进度栏，避免残留上一次的旧进度
            if (msg.includes("正在启动")) {
                progressLabel.text = "启动中..."
                progressLabel.color = "#00ff00"
            } else if (msg.includes("所有进程已关闭")) {
                progressLabel.text = "空闲"
                progressLabel.color = "#00ff00"
            }

            // 当检测到推流成功后，自动弹出对话框让你选 IP
            if (msg.includes("推流已启动")) {
                urlDialog.open()
            }
        }

        function onErrorOccurred(errMsg) {
            statusText.color = "red"
            statusText.appendLog("[错误] " + errMsg)
            progressLabel.text = "出错"
            progressLabel.color = "red"
        }

        function onProgressMessage(msg) {
            progressLabel.text = msg
            progressLabel.color = "#00ff00"
        }
    }
}