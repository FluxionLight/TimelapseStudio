# 时序 · Timelapse Studio

独立的 Windows 延时摄影应用，使用 C++20、Qt 和 Windows 原生采集接口。当前版本：**0.2.0**。

## 功能

- 屏幕、应用窗口、摄像头、字幕 / 时间、图片和色块来源。
- 多套场景布局，各自保存画布尺寸和背景；支持旋转、镜像、裁剪、透明度及边界吸附。
- 实时监视独立于延时采样间隔；暂停时挂起最后一帧，继续及完成保存时显示收起动效。
- 可配置拍摄间隔、成片帧率、码率、输出文件夹和自动停止条件。
- 采样帧持续送入 FFmpeg，支持硬件 H.264 编码，直接写入 MP4，不生成中间图片序列。
- 用纯色覆盖选定私人窗口所在区域，继续拍摄。
- 保存后向 Rywd 1.7+ 投递按拍摄日期关联的任务，引用原 MP4，支持离线排队和重复投递去重。

具体操作见 [使用说明](使用说明.md)。

## 构建与运行

项目源码位于 `src/`，不依赖 OBS 进程或 OBS 库。当前构建脚本适用于 Windows x64，需要：

1. MSVC C++20 工具链、Windows SDK 和 C++/WinRT 头文件。
2. Qt 6.11.1 的头文件与 x64 MSVC 导入库，放到 `build-deps/qt/`；下载来源见 `build-deps/SOURCE.txt`。也可运行 `python fetch_qt_sdk.py` 获取开发文件，该辅助脚本需要 Python 和命令行 `7z`。
3. 根据本机安装位置调整 `build.cmd` 中的 `vcvars64.bat` 和 Windows SDK 路径，然后运行 `build.cmd`。

运行时将兼容的 Qt Core、GUI、Widgets、SVG 动态库及所需平台 / 图像插件放在应用目录，并将 FFmpeg 放到 `tools/ffmpeg.exe`。FFmpeg 下载来源及原始包校验值见 `tools/SOURCE.txt`。构建脚本不会下载或打包这些运行依赖。

程序的个人设置、场景和本地队列保存在应用目录的 `data/` 中。仓库通过 `.gitignore` 排除个人数据、视频、测试截图、运行依赖和编译产物，仅保留源码、资源、构建脚本及依赖来源说明。

## 许可证

本项目的原创代码和资源使用 [MIT License](LICENSE)，版权所有 © 2026 FluxionLight。

Qt、FFmpeg 等第三方组件保留各自的许可证，MIT 许可证不替代其原有许可。

## 第三方依赖

第三方组件及对应许可说明见 [NOTICE.md](NOTICE.md) 和 `licenses/`。本仓库不包含 Qt 或 FFmpeg 的可执行二进制文件。
