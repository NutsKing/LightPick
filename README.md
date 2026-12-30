<p align="center">
  <img src="windows/icon.svg" width="76" alt="LightPick 图标">
</p>

<h1 align="center">LightPick · 轻选</h1>

<p align="center">在手机上滑动，在电脑上用方向键。先看图，最后再决定去留。</p>

<p align="center">
  <a href="android/README.md">Android 1.3</a> ·
  <a href="windows/README.md">Windows 1.8</a>
</p>

LightPick 是一款本地审片工具。打开相册或文件夹后，你可以连续翻看照片，只给少数照片打标。中途退出也没关系，下次打开同一组照片时，可以从上次的位置继续。

**两组标记的含义由你决定。** 比如，从一千张连拍里找十张好片，可以只给好片打金色标记。如果整组照片都想留，只想挑出几张失焦的，也可以只给失焦的照片打紫色标记。审片结束后，再分别决定每组照片的去向。

## 选择平台

| 平台 | 系统要求 | 主要功能 | 源码与说明 |
| --- | --- | --- | --- |
| Android 1.3 | Android 11 及以上 | 手势打标、双指缩放、按相册续审、系统回收站 | [android/](android/) · [使用与构建](android/README.md) |
| Windows 1.8 | Windows 10 1607 及以上，x64 | 方向预读、性能设置、动态照片、沉浸浏览、卡片模式、旋转和自定义快捷键 | [windows/](windows/) · [使用与构建](windows/README.md) |

两个客户端独立运行。照片和审片记录保存在本机，不需要账号，进度不跨设备同步。

## 从浏览到整理

| 操作 | Android | Windows 默认按键 |
| --- | --- | --- |
| 上一张 / 下一张 | 右滑 / 左滑 | ← / → 或鼠标滚轮 |
| 加入金色组 | 上滑 | ↑ |
| 加入紫色组 | 下滑 | ↓ |
| 取消标记 / 换组 | 再滑同一方向 / 滑相反方向 | 再按同一方向 / 按相反方向 |
| 复制当前原文件 | — | 右键「复制图片文件」或 Ctrl + C，在资源管理器粘贴 |
| 图片信息 | — | 右键「图片信息」或 I |
| 放大查看 | 双击或双指缩放 | Ctrl + 滚轮缩放，双击或空格切换原始大小 |
| 隐藏界面 | 轻点照片收起工具栏 | Tab 进入沉浸模式 |
| 分组整理 | 点进度栏或「分组」 | Enter |

进度条区分 **金色组、紫色组、已审未标记、未审核**。成功显示后停留约半秒，或显示后翻页，照片就会计入已审。预加载和邻图预览不改变审核状态。

Android 版在右上角显示「○ 已审未标记」，未审核时不显示角标。开启自动前进后，打标反馈约 90 毫秒，翻页动画约 110 毫秒。实际显示时间还取决于下一张是否已加载。

Windows 版默认优先用 libjpeg-turbo 读取 JPEG。可在「设置 → 性能」切换 JPEG 解码器。静态预览在独立进程中完成，超时后可以重试或继续翻页。

Windows 版在本次启动后首次查看支持的动态 HEIC 或 WebP 时，自动播放一遍，随后恢复静态图。右下角的 ▶ 表示可以单击大图重播。普通滚轮仍用于翻页，按住 Ctrl 滚动可围绕指针缩放。

整理时，三个已审组默认全部保留。选择要移走的组后，可以逐张复核、排除例外，再确认操作。**未审核的照片始终留在原处。**

- **Android** 通过系统确认将选中的照片移入回收站。
- **Windows** 将选中的文件移到原目录下的 `LightPick_待删_日期_时间` 子文件夹。需要恢复时，把文件移回原目录并按 F5 刷新。

<details>
<summary>查看 Android 分组处理界面</summary>

<p align="center">
  <img src="android/docs/group-review.png" width="300" alt="Android 分组处理示例，金色组保留，紫色组和未标记组待删，未审核照片不参与处理">
</p>

</details>

Windows 的「设置 → 性能」提供节省内存、均衡、极速审片三档预设，也可自定义缓存容量、沿当前方向预读的照片数和大图解码线程上限。默认使用 1 GB 缓存，预读 12 张，最多同时解码 4 张大图。详见[性能设置](windows/README.md#性能设置)。

## 图片与隐私

- Android 通过 MediaStore 读取已授权的本地图片，格式支持取决于设备。
- Windows 支持 JPEG、PNG、HEIC、WebP、GIF、BMP、TIFF 等常见格式。常见 HEIC 和 WebP 使用内置解码器，按 I 可以查看首屏用时、WebP 帧数或 HEIC 动态内容识别结果。部分格式需要系统解码器。Windows 版跳过相机 RAW 文件和子文件夹。
- 打标不会改写原图。Windows 的旋转角度单独保存在本地，原图像素和 EXIF 保持不变。

## 从源码构建

以下命令从仓库根目录执行。两个平台可以分别构建。

### Android

使用 JDK 17 和 Android SDK 35。用 Android Studio 打开 [android/](android/)，或配置好 `ANDROID_HOME` 后在 PowerShell 运行以下命令。

```powershell
.\android\gradlew.bat -p android :app:assembleDebug
```

在 Linux 或 macOS 上可运行以下命令。

```sh
sh android/gradlew -p android :app:assembleDebug
```

调试 APK 输出到 `android/app/build/outputs/apk/debug/`。首次构建需要下载 Gradle 和依赖。升级已有安装前，请先确认签名一致，卸载会清除本机进度。添加 Gradle 参数 `-PparallelInstall` 可使用独立应用 ID 构建并行安装版，进度互相独立。

### Windows

使用 Linux 或 WSL，准备 MinGW-w64 x64 POSIX 线程工具链、CMake 3.24 或更新版本、NASM、Ninja、Bash 和 tar。第三方解码库的源码包已随仓库提供。

```sh
bash windows/build-linux.sh
```

构建结果为 `windows/LightPick-Windows-1.8.exe`，可在 Windows x64 上直接运行。

## 开发与测试

- [Android 测试与项目结构](android/README.md#二次开发) 包含分组逻辑、手势、进度恢复和旧版记录迁移测试。
- [Windows 构建与测试](windows/README.md#从源码构建和测试) 包含文件筛选、批量移动、旋转、快捷键、缩放、性能设置、加载队列、图片解码和动态播放测试。
- Windows 版使用 libheif、libde265 和 libwebp。第三方许可见 [THIRD-PARTY.txt](windows/THIRD-PARTY.txt) 和各依赖源码包中的 `COPYING`。
