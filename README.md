# RTSP 多路推流控制台

一个 Windows 桌面小工具：选几个本地视频，一键把它们**同时循环推流**到本地 MediaMTX 服务，并直接给出每路的 `rtsp://` 地址，方便同事或观众用 VLC 等播放器拉流。

![界面截图](docs/screenshot.png)

## 特性

- **多路并发**：一次导入多个视频，每路独立启动/停止，互不影响
- **共享一个 MediaMTX**：N 路流复用同一个 RTSP 服务（8554），不用起 N 个服务
- **状态可见**：每路显示 `空闲 / 等待服务 / 启动中 / 推流中 / 停止中 / 错误`，并显示已推时长
- **地址即取即用**：按选定的局域网 IP 生成地址，支持单条复制和一键复制全部
- **不卡界面**：全部基于 `QProcess` 信号异步驱动，没有任何同步 `waitFor*` 阻塞 UI
- **长时间运行不涨内存**：日志是有界环形缓冲（默认 300 行），子进程输出只保留尾部若干行
- **记得你的配置**：mediamtx / ffmpeg 路径、视频列表、选中的推流 IP 都通过 `QSettings` 持久化
- **干净退出**：关窗口即回收所有 `ffmpeg` / `mediamtx`，不留孤儿进程占用端口

## 环境要求

| 项目 | 要求 |
|---|---|
| 系统 | Windows 10 1809+ / Windows 11，64 位 |
| Qt | **6.10 以上**（开发环境：Qt 6.11.1 + MinGW 13.1 64-bit） |
| 外部程序 | [MediaMTX](https://github.com/bluenviron/mediamtx)、[FFmpeg](https://ffmpeg.org/) |

> 两个外部程序**不随本项目分发**，请自行下载，并在界面上指定 `exe` 位置（下次启动会自动记住）。
> FFmpeg 用 static 或 shared 构建都可以；shared 构建时把 `ffmpeg.exe` 和同目录的 DLL 一起保留即可。

## 构建

用 Qt Creator 打开 `CMakeLists.txt` 直接构建，或命令行：

```bat
cmake -S . -B build\release -G "MinGW Makefiles" -DCMAKE_BUILD_TYPE=Release ^
  -DCMAKE_PREFIX_PATH=C:/Qt/6.11.1/mingw_64
cmake --build build\release --parallel
```

## 使用

1. 指定 `mediamtx.exe` 与 `ffmpeg.exe` 路径（只需一次）
2. 点「导入视频...」，可多选
3. 点「全部开始」，每路状态会变成「推流中」
4. 点「复制地址」或「复制全部地址」，把 `rtsp://<IP>:8554/<流名>` 发给对方
5. 对方用 VLC：「媒体 → 打开网络串流」，粘贴地址

流名由文件名生成：非字母数字字符替换为下划线、去掉首尾下划线；**全中文文件名会回退成 `stream`、`stream-2`…**（保证地址可复制、可排查）。重名会自动加序号。

## 打包（可选）

`package.bat` 完成 Release 构建 + `windeployqt` 部署 + 打 zip，目标机器**无需安装 Qt**：

```bat
rem 三个路径都可通过环境变量覆盖，默认值是开发机上的 Qt 安装位置
set QTDIR=C:\Qt\6.11.1\mingw_64
set MINGW=C:\Qt\Tools\mingw1310_64
set CMAKE_EXE=C:\Qt\Tools\CMake_64\bin\cmake.exe
set APP_VERSION=3.0

package.bat
```

产物：

- `dist\` —— 可直接运行的分发目录
- `RTSP-win64_V3.0.zip` —— 发给别人的压缩包（36 MB 左右）

## 配置存储位置

`HKEY_CURRENT_USER\Software\RTSP\RTSPController`：

| 键 | 内容 |
|---|---|
| `paths/mediamtx` | mediamtx.exe 路径 |
| `paths/ffmpeg` | ffmpeg.exe 路径 |
| `videos/list` | 视频列表 |
| `net/selectedIp` | 上次选中的推流 IP |

删掉整个 `RTSPController` 键即可恢复初始状态。

## 架构

| 文件 | 职责 |
|---|---|
| `streamcontroller.*` | 编排：共享 MediaMTX 生命周期、8554 端口探测、聚合状态、剪贴板、配置持久化 |
| `streammodel.*` | `StreamItem`（一路 = 一个 ffmpeg + 状态机）与 `StreamModel` 列表模型 |
| `logmodel.*` | 有界日志模型（默认 300 行） |
| `Main.qml` | 界面（列表、IP 下拉、Toast、虚拟化日志视图） |

设计要点：

- MediaMTX 的就绪判断靠 **TCP 探测 8554**，而不是 `sleep` 固定时长
- 子进程输出必须持续读取，否则管道写满会让进程卡死在写日志上
- `QProcess` 的 `FailedToStart` **不会**触发 `finished`，需要单独收尾（否则状态永远停在「启动中」）
- 控制台程序收不到 `WM_CLOSE`，停止时靠定时器兜底 `kill()`

## 常见问题

**首次点「开始推流」Windows 防火墙弹窗？**
必须允许，MediaMTX 需要监听 8554，否则局域网其他机器拉不到流。

**日志提示「端口 8554 已有服务在监听，直接复用」？**
上次异常退出残留了 `mediamtx.exe`，程序会自动复用它；想彻底重置，先在任务管理器里结束旧的 `mediamtx.exe`。

**提示「FFmpeg 启动失败」？**
路径不对，或 shared 构建的 FFmpeg 缺少同目录 DLL（典型表现是 `0xc000007b`）。

**拉流画面卡顿/黑屏？**
本工具用 `-c copy` 直接转发，不解码不转码。若源视频是 HEVC/AV1，部分播放器可能不支持，建议用 H.264 + AAC 的素材。

## 许可证

本项目采用 [MIT](LICENSE)。第三方依赖：

- **Qt 6** —— LGPLv3，动态链接使用；如分发二进制，请随附 Qt 的 LGPL 文本并允许用户替换 Qt 库
- **MediaMTX** —— MIT
- **FFmpeg** —— 以独立进程调用，不随本项目分发；如自行分发 FFmpeg 二进制，请遵守其许可证（多为 GPL）
