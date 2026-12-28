// JNI surface of the Snapmaker Orca mobile port.
//
// M1 brought the engine up headless: mirror the vendor catalog into <data>/system, then let
// PresetBundle do the desktop startup (the recipe is src/slicer_perf_test/U1Config.cpp). M2.1 adds the
// preset switching / parameter editing the UI needs, plus model import.
//
// Every entry point answers JSON: {"ok": ...} on success, {"ok": false, "error": "..."} on failure.

#include <jni.h>

#include <android/log.h>

#include <exception>
#include <filesystem>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <vector>

#include "nlohmann/json.hpp"

#include "libslic3r/AppConfig.hpp"
#include "libslic3r/Model.hpp"
#include "libslic3r/Preset.hpp"
#include "libslic3r/PresetBundle.hpp"
#include "libslic3r/PrintConfig.hpp"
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
std::unique_ptr<Slic3r::Model>        g_model;
// The UI's parameter edits, applied on top of the selected presets. Keeping them here instead of
// writing into the presets keeps "reset to preset" free: dropping this config is the reset.
Slic3r::DynamicPrintConfig g_overrides;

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

json catalog()
{
    if (!g_bundle)
        throw std::runtime_error("init() has not run");
    json result;
    result["printer"]   = g_bundle->printers.get_selected_preset().name;
    result["print"]     = g_bundle->prints.get_selected_preset().name;
    result["filament"]  = g_bundle->filaments.get_selected_preset().name;
    result["prints"]    = describe(g_bundle->prints);
    result["filaments"] = describe(g_bundle->filaments);
    result["printers"]  = describe(g_bundle->printers);
    return result;
}

Slic3r::PresetCollection &collection_of(const std::string &kind)
{
    if (!g_bundle)
        throw std::runtime_error("init() has not run");
    if (kind == "print")
        return g_bundle->prints;
    if (kind == "filament")
        return g_bundle->filaments;
    if (kind == "printer")
        return g_bundle->printers;
    throw std::runtime_error("unknown preset kind: " + kind);
}

// The parameters the M2.1 UI offers. Keys are candidates: a key the selected presets do not define is
// skipped, so profile-naming drift (BBS vs. upstream) cannot break the list.
struct EditableKey
{
    const char *key;
    bool        numeric;   // number pad vs. free text in the UI
};

const std::vector<EditableKey> &editable_keys()
{
    static const std::vector<EditableKey> keys = {
        {"layer_height", true},
        {"initial_layer_print_height", true},
        {"wall_loops", true},
        {"top_shell_layers", true},
        {"bottom_shell_layers", true},
        {"sparse_infill_density", true},
        {"sparse_infill_pattern", false},
        {"enable_support", true},
        {"support_type", false},
        {"brim_type", false},
        {"seam_position", false},
        {"outer_wall_speed", true},
        {"inner_wall_speed", true},
        {"sparse_infill_speed", true},
        {"initial_layer_speed", true},
        {"nozzle_temperature", true},
        {"nozzle_temperature_initial_layer", true},
        {"hot_plate_temp", true},
        {"hot_plate_temp_initial_layer", true},
        {"filament_type", false},
        {"filament_flow_ratio", true},
        {"filament_diameter", true},
    };
    return keys;
}

// The selected presets plus the UI's edits: the single source of truth for what will be sliced.
Slic3r::DynamicPrintConfig effective_config()
{
    Slic3r::DynamicPrintConfig config = g_bundle->full_config();
    config.apply(g_overrides, true);
    return config;
}

json config_snapshot()
{
    const Slic3r::DynamicPrintConfig config = effective_config();
    json result;
    result["printer"]  = g_bundle->printers.get_selected_preset().name;
    result["print"]    = g_bundle->prints.get_selected_preset().name;
    result["filament"] = g_bundle->filaments.get_selected_preset().name;
    json values        = json::object();
    for (const EditableKey &entry : editable_keys()) {
        const Slic3r::ConfigOption *option = config.option(entry.key);
        if (option == nullptr)
            continue;
        values[entry.key] = {{"value", config.opt_serialize(entry.key)}, {"numeric", entry.numeric}};
    }
    result["values"] = std::move(values);
    return result;
}

json select_preset(const std::string &kind, const std::string &name)
{
    Slic3r::PresetCollection &collection = collection_of(kind);
    if (!collection.select_preset_by_name(name, true))
        throw std::runtime_error("cannot select " + kind + " preset: " + name);
    // A new printer changes which filaments/prints are compatible, and vice versa.
    g_bundle->update_compatible(Slic3r::PresetSelectCompatibleType::Always);
    return config_snapshot();
}

json set_config_value(const std::string &key, const std::string &value)
{
    const Slic3r::DynamicPrintConfig config = effective_config();
    if (config.option(key) == nullptr)
        throw std::runtime_error("unknown parameter: " + key);
    // This Orca vintage requires a substitution context; EnableSilent makes unknown values non-fatal.
    Slic3r::ConfigSubstitutionContext substitutions(Slic3r::ForwardCompatibilitySubstitutionRule::EnableSilent);
    g_overrides.set_deserialize(key, value, substitutions);
    return config_snapshot();
}

json describe_model()
{
    json result;
    if (!g_model) {
        result["loaded"] = false;
        return result;
    }
    result["loaded"] = true;
    json objects     = json::array();
    for (const Slic3r::ModelObject *object : g_model->objects) {
        const Slic3r::BoundingBoxf3 box = object->bounding_box_approx();
        json item;
        item["name"]      = object->name;
        item["instances"] = object->instances.size();
        item["triangles"] = object->mesh().stats().number_of_facets;
        item["size"]      = {box.size().x(), box.size().y(), box.size().z()};
        item["min"]       = {box.min.x(), box.min.y(), box.min.z()};
        item["max"]       = {box.max.x(), box.max.y(), box.max.z()};
        objects.push_back(std::move(item));
    }
    const Slic3r::BoundingBoxf3 box = g_model->bounding_box_approx();
    result["objects"]               = std::move(objects);
    result["size"]                  = {box.size().x(), box.size().y(), box.size().z()};
    result["min"]                   = {box.min.x(), box.min.y(), box.min.z()};
    result["max"]                   = {box.max.x(), box.max.y(), box.max.z()};
    return result;
}

json import_model(const std::string &path)
{
    if (!g_bundle)
        throw std::runtime_error("init() has not run");
    if (!fs::is_regular_file(path))
        throw std::runtime_error("file not found: " + path);

    // The 3MF reader writes project settings into this config; M2.1 slices with the app's presets
    // instead, so the imported project config is deliberately dropped (LoadConfig is not requested).
    Slic3r::DynamicPrintConfig            project;
    project.apply(Slic3r::FullPrintConfig::defaults());
    Slic3r::ConfigSubstitutionContext     substitutions(Slic3r::ForwardCompatibilitySubstitutionRule::EnableSilent);
    Slic3r::Model loaded = Slic3r::Model::read_from_file(
        path, &project, &substitutions,
        Slic3r::LoadStrategy::AddDefaultInstances | Slic3r::LoadStrategy::LoadModel | Slic3r::LoadStrategy::Silence);
    if (loaded.objects.empty())
        throw std::runtime_error("no printable object in file: " + path);
    g_model = std::make_unique<Slic3r::Model>(std::move(loaded));
    return describe_model();
}

json clear_model()
{
    g_model.reset();
    return describe_model();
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

extern "C" JNIEXPORT jstring JNICALL
Java_com_snapmaker_orca_mobile_engine_Native_selectPreset(JNIEnv *env, jobject, jstring kind, jstring name)
{
    return guarded(env, [&] { return select_preset(to_std(env, kind), to_std(env, name)); });
}

extern "C" JNIEXPORT jstring JNICALL
Java_com_snapmaker_orca_mobile_engine_Native_config(JNIEnv *env, jobject)
{
    return guarded(env, [] { return config_snapshot(); });
}

extern "C" JNIEXPORT jstring JNICALL
Java_com_snapmaker_orca_mobile_engine_Native_setConfig(JNIEnv *env, jobject, jstring key, jstring value)
{
    return guarded(env, [&] { return set_config_value(to_std(env, key), to_std(env, value)); });
}

extern "C" JNIEXPORT jstring JNICALL
Java_com_snapmaker_orca_mobile_engine_Native_importModel(JNIEnv *env, jobject, jstring path)
{
    return guarded(env, [&] { return import_model(to_std(env, path)); });
}

extern "C" JNIEXPORT jstring JNICALL
Java_com_snapmaker_orca_mobile_engine_Native_model(JNIEnv *env, jobject)
{
    return guarded(env, [] { return describe_model(); });
}

extern "C" JNIEXPORT jstring JNICALL
Java_com_snapmaker_orca_mobile_engine_Native_clearModel(JNIEnv *env, jobject)
{
    return guarded(env, [] { return clear_model(); });
}
