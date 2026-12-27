// JNI surface of the Snapmaker Orca mobile port (M1: engine bring-up + preset catalog).
//
// The startup sequence is the headless one this repository already runs on Android in
// src/slicer_perf_test/U1Config.cpp: point the engine at the extracted resources and a writable data
// dir, mirror the vendor catalog into <data>/system (the only place
// PresetBundle::load_system_presets_from_json looks), then let PresetBundle do the desktop startup.
// Every entry point answers JSON: {"ok": ...} on success, {"error": "..."} on failure.

#include <jni.h>

#include <android/log.h>

#include <exception>
#include <filesystem>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>

#include "nlohmann/json.hpp"

#include "libslic3r/AppConfig.hpp"
#include "libslic3r/Preset.hpp"
#include "libslic3r/PresetBundle.hpp"
#include "libslic3r/Utils.hpp"

// libslic3r's headers alias `fs` to boost::filesystem at global scope, so the std::filesystem alias
// has to stay inside this translation unit's anonymous namespace (as src/slicer_perf_test/U1Config.cpp does).
namespace {

namespace fs = std::filesystem;
using nlohmann::json;

constexpr const char *LOG_TAG = "orcacore";

// The printer the UI starts with: Snapmaker's flagship in the vendored profile tree
// (submodules/Profiles/Snapmaker.json, machine_model_list).
constexpr const char *PREFERRED_MODEL   = "Snapmaker U1";
constexpr const char *PREFERRED_VARIANT = "0.4";

std::mutex                            g_mutex;
std::unique_ptr<Slic3r::AppConfig>    g_app;
std::unique_ptr<Slic3r::PresetBundle> g_bundle;

std::string to_std(JNIEnv *env, jstring value)
{
    if (value == nullptr)
        return {};
    const char *utf = env->GetStringUTFChars(value, nullptr);
    std::string out = utf != nullptr ? utf : "";
    if (utf != nullptr)
        env->ReleaseStringUTFChars(value, utf);
    return out;
}

// The engine discovers vendor catalogs only as <data>/system/<Vendor>.json, so the read-only APK
// payload is mirrored into the writable data dir. Copying unconditionally costs a few MB per start
// and keeps the data dir in step with an app update that shipped new profiles.
std::size_t mirror_vendor_presets(const fs::path &profiles, const fs::path &system)
{
    std::error_code ec;
    fs::create_directories(system, ec);
    std::size_t copied = 0;
    for (const auto &entry : fs::directory_iterator(profiles, ec)) {
        if (!entry.is_regular_file() || entry.path().extension() != ".json")
            continue;
        const fs::path vendor_dir = profiles / entry.path().stem();
        fs::copy_file(entry.path(), system / entry.path().filename(), fs::copy_options::overwrite_existing, ec);
        if (!fs::is_directory(vendor_dir, ec))
            continue;
        for (const auto &file : fs::recursive_directory_iterator(vendor_dir, ec)) {
            if (!file.is_regular_file() || file.path().extension() != ".json")
                continue;
            const fs::path target = system / entry.path().stem() / file.path().lexically_relative(vendor_dir);
            fs::create_directories(target.parent_path(), ec);
            fs::copy_file(file.path(), target, fs::copy_options::overwrite_existing, ec);
            ++copied;
        }
    }
    return copied;
}

// begin()/end() skip the "- default -" entries that every PresetCollection starts with.
json describe(const Slic3r::PresetCollection &collection)
{
    json presets = json::array();
    for (const Slic3r::Preset &preset : collection) {
        json item;
        item["name"]    = preset.name;
        item["visible"] = preset.is_visible;
        if (preset.type == Slic3r::Preset::TYPE_PRINTER) {
            item["model"]   = preset.config.opt_string("printer_model");
            item["variant"] = preset.config.opt_string("printer_variant");
        }
        presets.push_back(std::move(item));
    }
    return presets;
}

json startup(const std::string &resources_dir, const std::string &data_dir)
{
    const fs::path profiles = fs::path(resources_dir) / "profiles";
    if (!fs::is_regular_file(profiles / "Snapmaker.json"))
        throw std::runtime_error("resources do not contain profiles/Snapmaker.json: " + resources_dir);

    Slic3r::set_resources_dir(resources_dir);
    Slic3r::set_data_dir(data_dir);
    // The engine opens TemporaryFile objects next to the data dir; /tmp does not exist on Android.
    std::error_code ec;
    fs::create_directories(fs::path(data_dir) / "temporary", ec);
    Slic3r::set_temporary_dir((fs::path(data_dir) / "temporary").string());
    const std::size_t mirrored = mirror_vendor_presets(profiles, fs::path(data_dir) / "system");

    auto app    = std::make_unique<Slic3r::AppConfig>();
    auto bundle = std::make_unique<Slic3r::PresetBundle>();
    bundle->setup_directories();

    Slic3r::PresetBundle::PresetPreferences preferred;
    preferred.printer_model_id = PREFERRED_MODEL;
    preferred.printer_variant  = PREFERRED_VARIANT;
    const Slic3r::PresetsConfigSubstitutions substitutions =
        bundle->load_presets(*app, Slic3r::ForwardCompatibilitySubstitutionRule::EnableSilent, preferred);

    // The first start has no vendor section in AppConfig, and a printer without an enabled
    // model/variant is invisible (Preset::set_visible_from_appconfig). Enable what the profiles
    // declare so the catalog is complete, then select again.
    for (const Slic3r::Preset &printer : bundle->printers) {
        const std::string model   = printer.config.opt_string("printer_model");
        const std::string variant = printer.config.opt_string("printer_variant");
        if (printer.vendor == nullptr || model.empty() || variant.empty())
            continue;
        app->set_variant(printer.vendor->id, model, variant, true);
    }
    bundle->load_selections(*app, preferred);

    json result;
    result["version"]       = Slic3r::header_slic3r_generated();
    result["resources"]     = Slic3r::resources_dir();
    result["data"]          = Slic3r::data_dir();
    result["vendor_files"]  = mirrored;
    result["substitutions"] = substitutions.size();
    result["printer"]       = bundle->printers.get_selected_preset().name;

    g_app    = std::move(app);
    g_bundle = std::move(bundle);
    return result;
}

json catalog()
{
    if (!g_bundle)
        throw std::runtime_error("init() has not run");
    json result;
    result["printer"]   = g_bundle->printers.get_selected_preset().name;
    result["prints"]    = describe(g_bundle->prints);
    result["filaments"] = describe(g_bundle->filaments);
    result["printers"]  = describe(g_bundle->printers);
    return result;
}

// Runs body under the engine lock and turns C++ exceptions into {"error": ...}: nothing may unwind
// through the JNI frame.
template<typename Body>
jstring guarded(JNIEnv *env, Body &&body)
{
    json payload;
    try {
        std::lock_guard<std::mutex> lock(g_mutex);
        payload        = body();
        payload["ok"] = true;
    } catch (const std::exception &error) {
        __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, "%s", error.what());
        payload = json{{"ok", false}, {"error", error.what()}};
    } catch (...) {
        __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, "unknown error");
        payload = json{{"ok", false}, {"error", "unknown error"}};
    }
    const std::string text = payload.dump();
    return env->NewStringUTF(text.c_str());
}

} // namespace

extern "C" JNIEXPORT jstring JNICALL
Java_com_snapmaker_orca_mobile_engine_Native_init(JNIEnv *env, jobject, jstring resources_dir, jstring data_dir)
{
    return guarded(env, [&] { return startup(to_std(env, resources_dir), to_std(env, data_dir)); });
}

extern "C" JNIEXPORT jstring JNICALL
Java_com_snapmaker_orca_mobile_engine_Native_presets(JNIEnv *env, jobject)
{
    return guarded(env, [] { return catalog(); });
}
