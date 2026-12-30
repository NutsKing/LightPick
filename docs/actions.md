# LightPick 自动构建与发布

仓库使用 GitHub 托管的 Ubuntu 24.04 运行器。工作流位于 [.github/workflows/lightpick.yml](../.github/workflows/lightpick.yml)，编译脚本在 [.github/scripts](../.github/scripts)。分支和 PR 构建不需要配置密码。

## 运行和下载

| 操作 | 工作流行为 | 下载位置 |
| --- | --- | --- |
| 向分支推送或提交 PR | 两端并行运行测试并编译 | Actions → LightPick → 对应运行记录 → Artifacts |
| Actions → LightPick → Run workflow | 手动构建两端测试包 | 同上 |
| 推送 windows-v1.8.0 形式的标签 | 只构建 Windows，创建 Release 草稿 | Releases → Draft |
| 推送 android-v1.3.0 形式的标签 | 只构建 Android，等待环境审批后签名并创建草稿 | Releases → Draft |

手动按钮要求工作流已在默认分支。Artifacts 保留 7 天，公共仓库的构建产物不能保存敏感文件。下载后解压。Windows 压缩包包含 EXE、许可和 SHA256SUMS.txt。Android 普通构建的应用名为「轻选 CI」，包名为 `io.nutsking.lightpick.ci`，使用临时调试签名。不同构建的调试签名可能不同，避免在测试版中保存重要进度。标签构建中的 unsigned.apk 是中间产物，请安装 Release 中签过名的 APK。

## 仓库设置

1. 在 Settings → Actions → General 允许 GitHub 官方 Actions。保持默认令牌权限只读。构建仅申请 contents: read，两个发布任务各自申请 contents: write。若组织策略禁止写 Release，需要管理员允许对应操作。无需添加个人访问令牌。
2. 在 Settings → Environments 新建 `android-signing`。将 Deployment branches and tags 设置为 Selected branches and tags，添加 **Tag** 规则 `android-v*`。不要添加同名分支规则。
3. 勾选 Required reviewers，选择可信维护者。个人单人仓库可以选自己并保留 Prevent self-review 为关闭状态。批准前核对标签、提交内容和工作流。建议用 Settings → Rules → Rulesets 限制创建、修改和删除两个平台的发布标签，保护默认分支并审核工作流改动。
4. 将以下两项添加到该环境的 Environment secrets。不要放进仓库文件、普通 Variables、日志、Issue 或 PR 描述。使用离线备份保管签名文件和密码。

| 名称 | 内容 |
| --- | --- |
| `ANDROID_KEYSTORE_BASE64` | keystore 文件的完整 Base64 单行文本 |
| `ANDROID_KEYSTORE_PASSWORD` | keystore 的密码，当前配置的私钥使用相同密码 |

当前发布目标为 `io.nutsking.lightpick.quick`。密钥别名为 `lpquick`。签名任务使用独立运行器，不拉取仓库源码，不运行 Gradle，仅在签名步骤加载密钥，并校验证书 SHA-256。原版项目已固定签名证书指纹。自行维护的分支如使用不同的签名身份，需使用自己的应用 ID、匹配的别名和密码，并在该环境的 Variables 设置 `ANDROID_CERT_SHA256` 为自己的证书指纹（小写十六进制，无冒号）。不同签名无法直接更新已有安装。

日常 CI 无法访问发布环境的密钥。不要把此工作流改为在 pull_request_target 中检出外部提交，也不要用签名任务处理任意外部运行上传的文件。发布任务只接收当前标签运行产生的指定文件。

## 发布

先将包含工作流和版本更新的提交合并到默认分支。在相应提交上创建新的三段式版本标签，逐个推送。已存在的两段式历史标签可保留。工作流不会回溯构建已有标签。

```powershell
git tag -a windows-v1.8.0 -m "LightPick Windows 1.8.0"
git push origin windows-v1.8.0
```

```powershell
git tag -a android-v1.3.0 -m "LightPick Android 1.3.0"
git push origin android-v1.3.0
```

Android 发布时，在 Actions 运行页面点 Review deployments，检查版本后批准 android-signing。两个平台仅创建草稿。到 Releases 编辑对应草稿，确认安装包和 SHA256SUMS.txt，检查自动生成的说明，按需删掉另一平台的提交记录，测试后点 Publish release。Windows EXE 目前没有 Authenticode 签名。发布任务不会覆盖已有 Release。

## 下次改版

- Windows 从 `windows/app.rc` 的 FILEVERSION 前三位生成版本号。同步更新 PRODUCTVERSION、清单、build-linux.sh 的输出文件名和界面版本文字。标签和输出名需要匹配。例如 FILEVERSION 1,9,0,0 对应 windows-v1.9.0，允许脚本输出 LightPick-Windows-1.9.exe 或 LightPick-Windows-1.9.0.exe。
- Android 读取实际构建出的 versionName，修改 `android/app/build.gradle` 的 versionName 并递增 versionCode。例如 1.4.0、5 对应 android-v1.4.0。正式构建使用 -PparallelInstall，测试构建使用 -PciPreview，二者的审片记录互相独立。
- 升级 Gradle Wrapper 时，核对并同步更新 Android 脚本中的 Wrapper JAR SHA-256 和 gradle-wrapper.properties 的发行包校验值。工作流中的外部 Actions 固定到完整提交 SHA，升级时核对官方版本。
- 若版本号不符，流程会拒绝发布。签名缺失、环境审批未通过或证书指纹不符时，不会创建 Android 草稿。修好环境配置后可在原运行记录点 Re-run failed jobs。若源码或工作流发生改变，应从新提交发布新标签。

## 本地验证

Windows 使用 MinGW-w64 POSIX、Ninja、NASM、CMake，执行六组核心测试及 PE x64 检查。Android 使用 JDK 17、SDK 35、Build Tools 34 和 35，运行 DeckTest、Robolectric 和 Gradle 构建。以下命令在 Linux 仓库根目录执行，结果位于 dist 目录。

```bash
GITHUB_OUTPUT=/dev/null bash .github/scripts/build-windows.sh
GITHUB_OUTPUT=/dev/null bash .github/scripts/build-android.sh
GITHUB_OUTPUT=/dev/null RELEASE_TAG=android-v1.3.0 bash .github/scripts/build-android.sh
```
