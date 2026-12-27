#!/usr/bin/env python3
"""Pack the Snapmaker profile catalog into the APK asset the app unpacks on first start.

usage: make_resources_zip.py <profiles_dir> <out.zip> [vendor ...]     (default vendor: Snapmaker)

Only the JSON presets of the selected vendors ship. The extracted tree keeps the
`profiles/<Vendor>.json` + `profiles/<Vendor>/**/*.json` layout, which is the only thing the engine
reads at startup (PresetBundle::load_system_presets_from_json), so the 77 MB of desktop resources
(images, STL covers, other vendors' catalogs) stays out of the APK for now.
"""
import os
import sys
import zipfile


def vendor_files(profiles, vendor):
    """The vendor catalog file itself plus every JSON preset it lists by sub_path."""
    catalog = os.path.join(profiles, vendor + ".json")
    if not os.path.isfile(catalog):
        raise SystemExit(f"{catalog} not found: is {profiles} the profiles directory?")
    files = [(vendor + ".json", catalog)]
    vendor_dir = os.path.join(profiles, vendor)
    for root, dirs, names in os.walk(vendor_dir):
        dirs.sort()
        for name in sorted(names):
            if name.endswith(".json"):
                path = os.path.join(root, name)
                files.append((os.path.join(vendor, os.path.relpath(path, vendor_dir)), path))
    # The shared filament library is loaded first by the engine whenever it is present.
    library = os.path.join(profiles, "OrcaFilamentLibrary.json")
    if os.path.isfile(library):
        files.append(("OrcaFilamentLibrary.json", library))
    return files


def main():
    if len(sys.argv) < 3:
        raise SystemExit(__doc__)
    profiles, out = sys.argv[1], sys.argv[2]
    vendors = sys.argv[3:] or ["Snapmaker"]

    entries = []
    for vendor in vendors:
        entries.extend(vendor_files(profiles, vendor))

    os.makedirs(os.path.dirname(os.path.abspath(out)), exist_ok=True)
    tmp = out + ".tmp"
    with zipfile.ZipFile(tmp, "w", zipfile.ZIP_DEFLATED, compresslevel=6) as archive:
        for relative, path in entries:
            archive.write(path, os.path.join("profiles", relative))
    os.replace(tmp, out)
    size = os.path.getsize(out) / (1 << 20)
    print(f"resources.zip: {len(entries)} files from {', '.join(vendors)}, {size:.1f} MiB")


if __name__ == "__main__":
    main()
