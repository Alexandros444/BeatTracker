#pragma once

#include <cstdint>
#include <filesystem>
#include <mutex>
#include <string>

namespace bt
{
// Local beat counter, stored as plain text you can read and edit:
//   total=<beats counted overall>
//   sinceReset=<beats since the last reset>
//   pinned=<1 keeps `total` fixed>
class BeatCounter
{
public:
    struct Values
    {
        uint64_t total = 0;
        uint64_t sinceReset = 0;
        bool pinned = false;
    };

    explicit BeatCounter (std::filesystem::path file);

    bool load (std::string& error);       // a missing file starts from zero
    bool save (std::string& error);       // writes only if changed; atomic replace
    bool saveIfDirty (std::string& error);

    void countBeat();
    void setTotal (uint64_t total);
    void resetSinceReset();
    void setPinned (bool pinned);

    Values values() const;
    const std::filesystem::path& file() const noexcept { return path; }

private:
    std::filesystem::path path;
    mutable std::mutex lock;
    Values v;
    bool dirty = false;
};
} // namespace bt
