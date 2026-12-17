// The custom Vulkan driver packages ([video] gpu_driver, the engine's render/vulkan_driver.h): which zips in drivers/ are
// listed, and how a choice names one. (Loading one needs an Adreno device: Android arm64 only.)

#include "test_framework.h"

#include "base/file.h"
#include "render/vulkan_driver.h"
#include "vfs/mod_archive.h"

#include <filesystem>
#include <string>

namespace {

namespace vd = gt3r::render::vulkan_driver;
using gt3r::Bytes;

Bytes text(const std::string& s) { return Bytes(s.begin(), s.end()); }

void write(const std::filesystem::path& p, const Bytes& b) { CHECK(gt3r::write_host_file(p.string(), b)); }

} // namespace

TEST(gpu_driver_packages_listed_from_their_meta_json) {
    const std::filesystem::path dir = std::filesystem::temp_directory_path() / "gt4r-gpu-drivers";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    const std::string meta = R"({"schemaVersion": 1, "name": "Turnip Gen8 V41", "description": "Mesa da3f9ea9",
        "author": "StevenMXZ", "packageVersion": "R4", "vendor": "Mesa", "driverVersion": "Vulkan 1.4.370", "minApi": 28,
        "libraryName": "libvulkan_freedreno.so"})";
    write(dir / "Turnip_Gen8_V41.zip", gt3r::write_zip({{"meta.json", text(meta)}, {"libvulkan_freedreno.so", text("ELF")}}));
    // in a top folder, as some packages are zipped
    write(dir / "b_folder.zip", gt3r::write_zip({{"pkg/meta.json", text(R"({"name": "In a folder", "libraryName": "libvulkan_x.so"})")},
                                                 {"pkg/libvulkan_x.so", text("ELF")}}));
    // left out: no meta.json, a library that is not in the zip, a library name with a path, not JSON, not a zip
    write(dir / "c_no_meta.zip", gt3r::write_zip({{"libvulkan_freedreno.so", text("ELF")}}));
    write(dir / "d_missing.zip", gt3r::write_zip({{"meta.json", text(R"({"name": "D", "libraryName": "libvulkan_d.so"})")}}));
    write(dir / "e_path.zip", gt3r::write_zip({{"meta.json", text(R"({"name": "E", "libraryName": "../libvulkan_e.so"})")},
                                               {"libvulkan_e.so", text("ELF")}}));
    write(dir / "f_bad.zip", gt3r::write_zip({{"meta.json", text("{not json")}, {"libvulkan_f.so", text("ELF")}}));
    write(dir / "g_not_a_zip.zip", text("hello"));
    write(dir / "readme.txt", text("not a package"));

    const std::vector<vd::Package> found = vd::find_packages(dir.string());
    CHECK(found.size() == 2);
    if (found.size() == 2) {
        const vd::Package& t = found[1];
        CHECK(found[0].id == "b_folder" && found[0].name == "In a folder" && found[0].library == "libvulkan_x.so");
        CHECK(t.id == "Turnip_Gen8_V41" && t.name == "Turnip Gen8 V41" && t.package_version == "R4");
        CHECK(t.driver_version == "Vulkan 1.4.370" && t.vendor == "Mesa" && t.author == "StevenMXZ" && t.min_api == 28);
        CHECK(t.library == "libvulkan_freedreno.so" && t.zip.ends_with("Turnip_Gen8_V41.zip"));
        // a choice names a package by its file name or its meta.json name, without regard to case
        CHECK(vd::find_package(found, "turnip_gen8_v41") == &t);
        CHECK(vd::find_package(found, " Turnip Gen8 V41 ") == &t);
        CHECK(vd::find_package(found, "Turnip") == nullptr);
    }
    CHECK(vd::is_system("") && vd::is_system("system") && vd::is_system(" System ") && vd::is_system("default"));
    CHECK(!vd::is_system("Turnip_Gen8_V41"));
    CHECK(vd::find_packages((dir / "none-here").string()).empty());
    std::filesystem::remove_all(dir);
}

TEST(gpu_driver_only_loaded_on_android_arm64) {
    // (a desktop build lists the packages but never loads one: the system's driver, SDL's hint untouched)
    if (vd::supported()) return;
    CHECK(!vd::active() && vd::in_use().empty());
}
