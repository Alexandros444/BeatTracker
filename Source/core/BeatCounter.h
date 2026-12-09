#pragma once

#include <cstdint>
#include <filesystem>
#include <mutex>
#include <string>

namespace bt
{
// Local beat counter, stored as plain text you can read and edit:
//   total=<beats counted overall>
// Other lines (such as sinceReset and pinned from older versions) are ignored.
class BeatCounter
{
public:
    explicit BeatCounter (std::filesystem::path file);

    bool load (std::string& error);       // a missing file starts from zero
    bool save (std::string& error);       // writes only if changed; atomic replace
    bool saveIfDirty (std::string& error);

    void countBeat();
    uint64_t total() const;
    const std::filesystem::path& file() const noexcept { return path; }

private:
    std::filesystem::path path;
    mutable std::mutex lock;
    uint64_t count = 0;
    bool dirty = false;
};
} // namespace bt
