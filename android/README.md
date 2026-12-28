# Android 层（A 路线：M0 引擎 + M1 APK）

目标：以 Snapmaker 分支为引擎基线，最终把 orcaslicer-android 的移动层（JNI/JSON 桥 + Compose 界面）
接上来。**M0** 已达成（引擎在 Android 上编出来并单独可跑）；**M1** 把引擎包进一个可安装的 APK：
能启动、能显示 Snapmaker 的机型/耗材预设。

## M1 结构与构建

```
android/
  configure-engine.sh     # 引擎两种构建共用的 CMake 参数（OpenCV 修补、SLIC3R_STATIC 等）
  build-engine.sh         # M0：libslic3r + U1C + slicer_perf_test
  build-app.sh            # M1：liborcacore.so + resources.zip → 暂存 → Gradle 出 APK
  mobile/
    CMakeLists.txt        # add_library(orcacore SHARED)（顶层 -DSLIC3R_BUILD_MOBILE_JNI=ON 才进来）
    jni/orcacore.cpp      # JNI：init(resources, data) / presets()
    make_resources_zip.py # 只打包 Snapmaker 目录（628 个 json，0.6 MiB）
  app/                    # Gradle 工程：AGP 8.5.2 / Kotlin 1.9.24 / Compose BOM 2024.09.00
    app/src/main/java/com/snapmaker/orca/mobile/{MainActivity,engine/{Native,Engine}}.kt
    app/src/main/AndroidManifest.xml
```

```sh
android/build-app.sh arm64-v8a     # 需要 deps + Android SDK + JDK 17 + gradle
#   APK: android/app/app/build/outputs/apk/debug/app-debug.apk
```

`build-app.sh` 与 `build-engine.sh` **共用** `build/engine-<abi>`：libslic3r 是耗时大头，APK 构建只是重配
一次、多编 `orcacore` 一个目标。CI 里因此先 `build-app.sh`、再 `SKIP_CONFIGURE=1 build-engine.sh`。

### native 侧（`mobile/jni/orcacore.cpp`）

不做 wx 桩、不抄参考版 117 个 cpp：M1 只需要引擎的启动流程，而这条流程仓库里已经有一个跑通的 Android
版本——`src/slicer_perf_test/U1Config.cpp`。`init()` 就是它的最小版：

1. `set_resources_dir/set_data_dir/set_temporary_dir`（后者必须自己建，Android 没有 `/tmp`）；
2. 把 `<resources>/profiles/*.json` 与 `<resources>/profiles/<Vendor>/**/*.json` 镜像到
   `<data>/system`——引擎只从这里发现厂商（`PresetBundle::load_system_presets_from_json`）；
3. `AppConfig::set_variant` 逐个启用预设里声明的 model/variant（没有 vendor 段时所有打印机都不可见，
   `Preset::set_visible_from_appconfig`），然后再 `load_selections` 一次；
4. `presets()` 返回 `{printer, prints[], filaments[], printers[]}`，每项带 `visible`。

### Kotlin 侧

- `Engine`：首启（或升级后）把 `assets/resources.zip` 解到 `filesDir/resources`，stamp 用
  `PackageInfo.lastUpdateTime`（写在解压**之后**，中断的解压下次重来）；数据目录 `filesDir/data`。
- `MainActivity`：三个 Tab——信息（引擎版本、当前机型、各类预设数、目录）、机型、耗材。只读引擎给的结果，
  没有设置编辑器。

### 首版砍掉的东西

GLES 3D 视图、wx 桩、117 个 core cpp、JSON 布局生成、Python 插件、设备/云界面、多 ABI（只 arm64-v8a）、
切片的 UI 入口。资源只打包 Snapmaker 预设（图片/床模型/其余 56 家厂商都不进 APK）。

### M1 实测（run 52061801454，commit 34c602c058）

| 产物 | 大小 | 说明 |
|---|---|---|
| `app-debug.apk` | 50 MB | 139 个条目：`classes.dex` 16.2 MB、`liborcacore.so` 61.3 MB、`libc++_shared.so` 8.9 MB、`assets/resources.zip` 0.5 MB |
| `liborcacore.so` | 61.3 MB（strip 后） | 静态链进 libslic3r + Boost/TBB/CGAL/OCCT/OpenCV 的必然结果 |
| `resources.zip` | 0.5 MB | 628 个 Snapmaker 预设 json |

app 作业耗时：恢复依赖缓存 → 出 APK 约 30 分钟（`JOBS=2`，libslic3r 一次编译约 22 分钟，Gradle 约 3 分钟）。
`libc++_shared.so` 还没 strip、`liborcacore.so` 没做 `--exclude-libs`，这两项是下一版缩体积的最直接手段。

### M2.1（v0.3.0）预设切换 / 参数覆盖 / 模型导入

native 侧在 `init`/`presets` 之外新增（都在 `android/mobile/jni/orcacore.cpp`）：

| JNI | 引擎调用 | 说明 |
|---|---|---|
| `selectPreset(kind, name)` | `PresetCollection::select_preset_by_name` + `PresetBundle::update_compatible(Always)` | 换机型会改变耗材兼容性，所以每次都重算 |
| `config()` / `setConfig(key, value)` | `PresetBundle::full_config()` + `DynamicPrintConfig g_overrides` | 参数只覆盖一层，改预设或重装都不污染 vendor json |
| `importModel(path)` / `model()` / `clearModel()` | `Model::read_from_file(..., AddDefaultInstances｜LoadModel｜Silence)` | 3MF 的工程配置故意不加载，一律用本机预设 |

参数表 `editable_keys()` 是**候选**键：先 `config.option(key)` 判存在再暴露，BBS/上游命名差异不会让 UI 炸。
Kotlin 侧拆成 `AppState`（状态 + IO 调度）+ `ui/{PresetsTab,ModelTab,InfoTab,Json}.kt`；失败信息除 Snackbar
外保留在 `lastError`，信息页可复查（手机上看 logcat 不方便）。

## 基线

- 上游：`Snapmaker/OrcaSlicer`，提交 `4f3c591d20`（2026-12-24，`release_2.5.0` 合并进 `main`）。
- 为什么不是 `v2.4.3` tag：`src/projectcore/3mf_engine`（U1C 内核）与 U1 3MF 转换只在 2.5.0 的合并提交里，
  `v2.4.3` 没有这个子模块。两者相差 1 个提交。
- 两个子模块已 **vendor 成普通文件**（见 `android/submodules.lock`），构建不再需要联网或 git submodule：

| 路径 | 上游 | 固定提交 |
|---|---|---|
| `src/projectcore/3mf_engine` | Snapmaker/3mf-engine (Apache-2.0) | `d1834ec9` |
| `submodules/Profiles` | Snapmaker/snapmaker-profiles (无 LICENSE 文件) | `1d1a3745` |

`cmake/Sync3mfEngine.cmake` 与 `cmake/SyncSnapmakerProfiles.cmake` 在检测到 `.gitmodules` 不存在时走离线路径。

## 为什么是"引擎-only"

移动层不编 wxWidgets GUI，只编 `libslic3r` + U1C 内核 + 依赖。M0 的门禁程序就用仓库自带的
`slicer_perf_test`（`src/slicer_perf_test`）：它直接走 `Model::read_from_file → Print::apply →
Print::process → export_gcode`，不启动 GUI，正好验证"引擎能在 Android 上切片"。

## 前置

- Android SDK + **NDK 29.0.14206865**（`sdkmanager 'ndk;29.0.14206865'`）
- CMake ≥ 3.28（用 3.31.x：CMake 4 与这批老依赖的 `cmake_minimum_required` 不兼容）+ Ninja：
  `python3 -m venv hosttools/pyenv && hosttools/pyenv/bin/pip install cmake==3.31.6 ninja`
- GNU m4（GMP/MPFR 的 autotools 构建）、JDK 17（M1 起编 APK 才需要）
- 磁盘：依赖源码 + 构建树按 30 GB 预留；内存 8 GB 以上，`JOBS` 默认取一半核数

## 步骤

一条命令（等价于 CI 里的两步）：

```sh
android/build-all.sh arm64-v8a      # deps（若缺）→ 引擎 + slicer_perf_test
```

分开跑：

```sh
export ANDROID_NDK=~/Android/sdk/ndk/29.0.14206865
DEPS_JOBS=2 android/build-deps.sh arm64-v8a   # Boost/TBB/CGAL/OCCT/OpenVDB/OpenCV/… → deps-android/arm64-v8a
JOBS=4 android/build-engine.sh arm64-v8a      # libslic3r + u1c + slicer_perf_test
```

在设备上验证（M0 通过判据）：

```sh
adb push build/engine-arm64-v8a/src/slicer_perf_test/slicer_perf_test /data/local/tmp/
adb push <model>.3mf /data/local/tmp/
adb push resources /data/local/tmp/resources      # profiles/i18n/shaders，运行期读取
adb shell /data/local/tmp/slicer_perf_test /data/local/tmp/<model>.3mf --resources /data/local/tmp/resources
```

## 参考：orcaslicer-android 当初怎么编的

它**没有任何 CI**（`.github/` 里只有一个 PR 模板），全部是本机脚本，README 明确要求 "Linux x86_64 + 约 60 GB 空闲磁盘"、
"用尽可能多的核"。它的纪律是：

| 环节 | 做法 |
|---|---|
| 源码 | `fetch-sources.sh` 按 commit 浅拉取 OrcaSlicer + wxWidgets，然后 `git apply` 一个大补丁（509 KB） |
| NDK | `env.sh` 里写死 `29.0.14206865`，`ANDROID_PLATFORM=android-28`，`ANDROID_STL=c++_shared` |
| 依赖 | `configure-deps.sh` 用 **SDK 自带的 CMake 3.22.1**（不是系统新版），`deps/` 超级构建 → 安装前缀 `deps-android/<abi>/usr/local`，下载缓存 `dl-cache/`；`run-deps.sh` **`ninja -j1 -k 0`**（注释写明：并行过高会把机器打死） |
| 引擎 | `configure-engine.sh` 用 CMake ≥3.28，`-DSLIC3R_GUI=OFF -DSLIC3R_STATIC=ON -DSLIC3R_PCH=OFF -DSLIC3R_CAD=ON -DBUILD_TESTS=OFF -DORCA_TOOLS=OFF`，`OpenCV_DIR=<prefix>/sdk/native/jni/abi-<abi>` |
| App | `mobile/build-mobile.sh`：`liborcacore.so` strip → `build/staging/jni/<abi>/`；`resources/` 用 `make_resources_zip.py` 打成带 `.orca-stamp` 的 `resources.zip` 放 assets；设置页布局 `gen_settings_layout.json`；Gradle 按 ABI 出 flavor、`useLegacyPackaging=true`、`noCompress += zip`、签名读 `ORCA_KEYSTORE` |
| 测试 | `x86_64` APK 跑 `start-test-emulator.sh` / `start-docker-emulator.sh`（模拟器的 ARM 转译跑 arm64 包） |

**结论**：它的"可复现"靠的是脚本固定 + 本地缓存（`dl-cache/`、`deps-android/`、`build/`），没有任何缓存上传/共享机制。
我们要复现这条路，就得把这三层缓存搬到 CI 里。

## CI（`.github/workflows/android-engine.yml`）

两步，用同一套 `android/*.sh`，不给 CI 单独写逻辑：

1. **deps**：`actions/cache` 两层——`dl-cache/`（源码包，按 `deps/**` 哈希）与 `deps-android/` + `build/deps-<abi>`（构建产物，
   按 NDK 版本 + ABI + `deps/**` + `deps/deps-android.cmake` + `android/submodules.lock` 哈希）。命中就跳过依赖构建。
   `timeout-minutes: 350`（作业上限 360，缓存必须在超时前落盘），`DEPS_JOBS=2`。
2. **app**：`fail-on-cache-miss: true` 恢复依赖 → `build-app.sh`（SDK/NDK/Gradle 8.7/JDK 17）→ 上传 APK → 再
   `SKIP_CONFIGURE=1 build-engine.sh` 出 `slicer_perf_test` 并上传。一次 configure、一次 libslic3r 编译。

工具链由本地 action `.github/actions/android-toolchain` 安装：NDK 直接下 `android-ndk-r29-linux.zip`（不需要 Android SDK）、
`pip install cmake==3.31.6 ninja`、`m4`。手动触发可指定 ABI 与 `rebuild_deps`。

**为什么不是 CMake 3.22.1 + SDK**：CI 上没有 Android SDK，引擎构建只需要 NDK 的 toolchain 文件；3.31.6 对这批老依赖的
`cmake_minimum_required(VERSION 2.8/3.0)` 仍兼容（4.x 会直接报错，见 traps #3）。若个别依赖在 3.31 下探测异常，再把
那一个依赖的配置降级处理，而不是整体降级。

## 本轮已改的东西（都可回滚，逐条对应 a-route-risks.md 的坑位）

| 文件 | 改动 | 对应坑位 |
|---|---|---|
| `cmake/Sync3mfEngine.cmake`、`cmake/SyncSnapmakerProfiles.cmake` | 无 `.gitmodules` 时走离线路径，版本号从 `android/submodules.lock` 读 | P0-1 |
| `CMakeLists.txt` | `find_package(OpenGL/GLEW/glfw3)` 收进 `if (SLIC3R_GUI)` | P0-2 |
| `src/CMakeLists.txt` | U1C 内核的 `add_subdirectory` 移出 GUI 分支（libslic3r 的 `U1EntryConversion.cpp` 要它的头）；部署目录与资源同步仍 GUI-only | P0-1/P0-3 |
| `src/libslic3r/CMakeLists.txt` | `fontconfig` 链接条件加 `ANDROID` 排除 | P0-2 |
| `deps/CMakeLists.txt` + `deps/deps-android.cmake` | 新增 Android 分支；GUI-only 依赖（GLFW/OpenCSG/Sentry/wxWidgets）置空 | P0-3 |
| `deps/{TBB,OpenCV,OpenSSL,GMP,MPFR}` | 移植 orcaslicer-android 验证过的交叉编译修补（libc++_shared 复制、OpenSSL android 目标、autotools CC/AR/RANLIB） | P0-3 |

## 已知未验证 / 下一轮第一件事

1. **本机没有 C/C++ 编译器也没有 NDK**，所以改动只做到：脚本可离线跑通、CMake 块配平、`cmake -P` 两个同步脚本通过、
   workflow/action 的 YAML 可解析、`bash -n` 全绿。真正的构建有两条路：本地装 NDK 29 跑 `android/build-all.sh`，
   或把仓库推到自己的 GitHub fork 后用 `workflow_dispatch` 跑 `android-engine`（工作流已就绪；当前仓库没有可推的远端，
   `gh` 也未登录）。第一轮预计会暴露 **更多依赖级修补**（OpenCV 4.6 的 Android 交叉编译、OpenVDB/OCCT 的 CMake 探测）。
2. OpenCV 仍保留（`libslic3r` 的 `opencv_world` 是 PUBLIC 依赖）。后续可按 P3 方案把 `TextureToColor` 的 3 处 `cv::Mat` 换掉，整块删掉 OpenCV。
3. `slicer_perf_test` 里写死了 U1 预设加载，非 U1 项目也会套 U1 打印机——验证其它机型时要换 CLI 或换参数。
4. GUI（Prepare/Preview/设置页）尚未接入；`SLIC3R_BUILD_PERF_TEST` 只是 M0 的探针。
