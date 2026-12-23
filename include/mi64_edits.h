#pragma once
// Installing the level edits file made by the MI64 level editors (desktop launcher, drag and drop).
#include <filesystem>
#include <string>

namespace mi64 {
    // True if the file starts with "MI64PATCH".
    bool is_edits_file(const std::filesystem::path& path);
    // Copies an edits file into place (the path set with mi64_set_level_patch_path); message says what happens next.
    bool install_edits_file(const std::filesystem::path& path, std::string& message);
    bool remove_edits_file(std::string& message);
    bool edits_file_present();
}
