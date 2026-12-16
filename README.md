# 绯音音乐

这是基于 Qt 6 Widgets、FFmpeg 和 SDL2 的 Windows 本地音乐播放器。

## 使用

从 [GitHub Releases](https://github.com/Yuuka-sama/src/releases) 下载 Windows x64 版 ZIP，完整解压后双击 `my_player_gui.exe`。请保留同目录的 DLL 和插件文件夹。自行编译到 `build-mingw` 的用户也可以运行 `run_gui.bat`。

导入时可多选文件，也可直接拖进窗口。首次导入后会开始播放，已有歌曲在播放时导入不会打断它。

- 点击「我的歌单」右侧的加号新建歌单。在该歌单内导入的歌曲也会加入「全部歌曲」。
- 右键歌曲可添加到其他歌单或从列表移除。点击当前歌曲旁的列表加号也可加入歌单。右键自建歌单可重命名或删除。
- 浏览其他歌单时继续按原歌单的顺序播放，点击歌曲才会切换播放队列。播放到最后一首时停止，手动切歌可首尾循环。
- 点击侧栏中间的箭头可以收起或展开列表。歌单、曲库、上次选择、音量及折叠状态保存在 `%APPDATA%/MyPlayer/library.ini`。移除曲目不会删除本地音频文件。
- 耳机轮廓与中间的波形由实际输出的双声道 PCM 振幅驱动。暂停或静音后会平滑回落。

| 快捷键 | 功能 |
| --- | --- |
| Ctrl + O | 导入音乐 |
| 空格 | 播放或暂停 |
| ← / → | 后退或快进 10 秒 |

## 封面与识曲

导入时优先读取文件内的歌名和歌手标签。缺失时尝试按「歌手 - 歌名」解析文件名。显示封面时依次尝试内嵌图片、同目录的 `cover.jpg`、`cover.png` 和 `folder.jpg`。没有可用图片时，虚线框内显示「暂无歌曲封面」，背景恢复为纯渐变。安装包不含示例歌曲或专辑图片。

「听歌识曲」支持识别当前音频或使用系统默认麦克风。点击对应操作后才会将最长 10 秒的单声道 WAV 片段发送至 [AudD](https://docs.audd.io/)。录音期间关闭弹窗可取消录音。识别当前歌曲后可以选择把结果保存到本地曲库，不会改写原文件。

留空使用 AudD 的限额试用令牌。可在弹窗临时填写个人令牌，或在启动前设置环境变量 `AUDD_API_TOKEN`。程序不会将令牌写入曲库。离线导入、标签读取和播放无需令牌。

## 本机构建和检查

沿用项目已有的 MinGW 工具链。在项目根目录运行以下 PowerShell 命令。

```powershell
$env:Path = "D:\Qt\Tools\mingw1310_64\bin;D:\Qt\Tools\CMake_64\bin;D:\Qt\6.11.2\mingw_64\bin;$env:Path"
cmake -S . -B build-mingw -G "MinGW Makefiles" -DCMAKE_PREFIX_PATH=D:/Qt/6.11.2/mingw_64 -DPLAYER_TESTS=ON
cmake --build build-mingw -j 5
ctest --test-dir build-mingw --output-on-failure
```

FFmpeg 和 SDL2 的默认目录在 `CMakeLists.txt` 中，可用 `-DFFMPEG_ROOT=...` 和 `-DSDL2_ROOT=...` 覆盖。GUI 依赖 Qt Widgets、Network 和 Concurrent，自动化测试另需 Qt Test。测试使用临时曲库、合成音频、SDL 虚拟音频设备和 Qt 离屏窗口，在构建目录生成不同状态的界面截图。

## Windows x64 免安装包

使用上述工具链在独立目录构建 Release 版。CPack 按清单将程序、运行库、插件、说明与第三方许可文件打包至 `dist/`。如果 Qt 安装位置不同，可用 `-DQT_LICENSES_DIR=...` 指定包含 Qt 许可文件 `LICENSE` 的目录。

```powershell
cmake -S . -B build-release -G "MinGW Makefiles" -DCMAKE_PREFIX_PATH=D:/Qt/6.11.2/mingw_64 -DCMAKE_BUILD_TYPE=Release
cmake --build build-release --target my_player_gui -j 5
cpack --config build-release/CPackConfig.cmake
```

本版使用 Qt 6.11.2、SDL 2.32.8、MinGW 13.1 和 FFmpeg 9.0.1。随包附带的 FFmpeg 共享库来自 [Gyan Windows builds](https://www.gyan.dev/ffmpeg/builds/)，对应的源码版本与构建选项见 `licenses/FFmpeg/README.txt`。
