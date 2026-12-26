# Android 层（A 路线，M0）

目标：以 Snapmaker 分支为引擎基线，最终把 orcaslicer-android 的移动层（JNI/JSON 桥 + Compose 界面）
接上来。**当前只做 M0：把引擎在 Android 上单独编出来并切一刀。**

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
2. **engine**：`fail-on-cache-miss: true` 恢复依赖，编 `slicer_perf_test`，产物上传 artifact。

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
