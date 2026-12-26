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

```sh
export ANDROID_NDK=~/Android/sdk/ndk/29.0.14206865
android/build-deps.sh arm64-v8a      # Boost/TBB/CGAL/OCCT/OpenVDB/OpenCV/… → deps-android/arm64-v8a
android/build-engine.sh arm64-v8a    # libslic3r + u1c + slicer_perf_test
```

在设备上验证（M0 通过判据）：

```sh
adb push build/engine-arm64-v8a/src/slicer_perf_test/slicer_perf_test /data/local/tmp/
adb push <model>.3mf /data/local/tmp/
adb push resources /data/local/tmp/resources      # profiles/i18n/shaders，运行期读取
adb shell /data/local/tmp/slicer_perf_test /data/local/tmp/<model>.3mf --resources /data/local/tmp/resources
```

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

1. **本机没有 C/C++ 编译器也没有 NDK**，所以以上改动只做到：脚本可离线跑通、CMake 块配平、`cmake -P` 两个同步脚本通过。
   真正的 `build-deps.sh` / `build-engine.sh` 需要在有 NDK 的机器上跑，第一轮预计会暴露 **更多依赖级修补**（OpenCV 4.6 的 Android
   交叉编译、OpenVDB/OCCT 的 CMake 探测），这是 M0 的预期工作量。
2. OpenCV 仍保留（`libslic3r` 的 `opencv_world` 是 PUBLIC 依赖）。后续可按 P3 方案把 `TextureToColor` 的 3 处 `cv::Mat` 换掉，整块删掉 OpenCV。
3. `slicer_perf_test` 里写死了 U1 预设加载，非 U1 项目也会套 U1 打印机——验证其它机型时要换 CLI 或换参数。
4. GUI（Prepare/Preview/设置页）尚未接入；`SLIC3R_BUILD_PERF_TEST` 只是 M0 的探针。
