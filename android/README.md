# 轻选 LightPick 1.2

Android 11 及以上的本地照片审片工具。无联网权限。照片和进度都留在手机里。

## 安装与升级

只有应用 ID 与签名匹配、版本满足升级条件时，才能覆盖安装并保留进度。卸载或清除应用数据会丢失审片进度。

- 1.1 的星标继承为上滑标记。旧版没有记录加星的手势方向，无法按原手势区分。未标记、未审核和浏览位置保留。
- 若直接从 1.0 升级，旧“待删”归到上滑组，旧“保留”归到未标记组。升级不会移动照片。
- 「全部照片」和单独文件夹的标记与进度各自保存。同一张原图一旦移入回收站，会影响所有相册的可见内容。

## 审片手势

| 操作 | 效果 |
| --- | --- |
| 向上滑 | 加入金色 ↑ 上滑组 |
| 向下滑 | 加入紫色 ↓ 下滑组 |
| 同方向再滑 | 取消该标记，回到未标记组 |
| 改为相反方向滑动 | 直接换到另一组 |
| 左滑 / 右滑 | 下一张 / 上一张，可在设置中交换方向 |
| 单击照片 | 显示或隐藏工具栏 |
| 双击或双指缩放 | 放大或还原，放大后拖动只平移图片 |

标记的照片在右上角常驻显示所属组别。缩略图以方向箭头区分。默认仅显示进度和标记，可在设置中常驻工具栏，也可以开启打标后自动前进。取消标记不会自动前进。

## 进度与分组处理

进度栏分别统计上滑、下滑、未标记、未审核，合计为当前可见的相册照片总数。照片显示后在前台停留约半秒，或显示后翻走，就自动算为已审。预加载不会改变状态。放弃加载直接翻过的照片仍为未审核。

点进度栏或「分组」即可进入处理页。全部审完后，在最后一张继续向下一张翻也会打开此页。每次新进入时三个已审组都默认为保留，未审核组始终不参加清理。

1. 点任意组名查看缩略图，点开大图可改到其他组。
2. 分别给上滑、下滑和未标记组选择「保留」或「待删」。可以同时选多组，也可以全部保留。保留会让照片留在原处。
3. 点「复核待删」检查合并后的名单。点击缩略图，再选「本次保留」，可以只排除这一张，原始标记不变。回到当前分组页可撤销例外。返回审片或离开这次处理后，下一次需要重新选择去留和例外。
4. 核对各组的张数，确认移入回收站，再由 Android 系统确认。每批最多 300 张。取消不会删除文件。

例如，可以把少量好片上滑，明确的废片下滑，有疑问的直接翻过。最后可以只删除下滑组，回看未标记组再做判断。

## 限制

- 通过 Android MediaStore 读取已授权的本地图片。Android 14 起可以仅授权部分图片。仅保存在云端的照片、视频和系统不支持的部分 RAW 格式不在支持范围内。
- 标记不会移动、复制、改写、收藏照片。编辑图片或重新索引后，系统可能将其视为新图。回收站的保存期限及恢复入口取决于设备。
- 为控制内存，预览最长边按设备内存限制在 1440、2048 或 2560 像素。适合初筛，不能保证原图像素级检查。
- 源码不含签名私钥。自行构建的调试 APK 由本机调试密钥签名，可能无法覆盖其他来源的安装包。

## 二次开发

用 Android Studio 打开包含 settings.gradle 的目录。安装 Android SDK 35 和 JDK 17，首次构建需下载 Gradle 和依赖。Windows PowerShell 在 Android 工程目录运行以下命令。

```powershell
.\gradlew.bat :app:assembleDebug
.\gradlew.bat :app:testDebugUnitTest
```

构建结果在 app/build/outputs/apk/debug/。命令行构建前请配置 ANDROID_HOME 或用 Android Studio 设置 SDK 路径。

- MainActivity 管理界面、权限、相册和系统回收站请求。
- Catalog 查询 MediaStore，Journal 使用 SQLite 事务保存标记和断点。
- Deck 管理固定顺序的浏览位置，Viewer 和 Motion 处理手势、缩放和动画，Meter 绘制四段进度，Loader 负责后台解码。
- app/src/test 中的 WorkflowTest 使用 Robolectric 和模拟照片目录，测试 Android 11 与 15 的双向翻页、标记、断点、分组、界面模式和旧版迁移。系统回收站未在一加实机验证。
- test/DeckTest.java 覆盖十万条记录、全部八种去留组合、单张例外与换组。Windows 已配置 JDK 和 ANDROID_HOME 时，在 Android 工程目录执行下列两条命令。

```powershell
javac -encoding UTF-8 -cp "$env:ANDROID_HOME\platforms\android-35\android.jar" -d build/deck-test app/src/main/java/io/nutsking/lightpick/Deck.java app/src/main/java/io/nutsking/lightpick/Catalog.java test/DeckTest.java
java -cp build/deck-test io.nutsking.lightpick.DeckTest
```
