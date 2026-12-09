#include "BeatCounter.h"

#include <charconv>
#include <fstream>
#include <sstream>

namespace bt
{
BeatCounter::BeatCounter (std::filesystem::path file) : path (std::move (file)) {}

bool BeatCounter::load (std::string& error)
{
    std::lock_guard g (lock);
    std::error_code ec;
    if (! std::filesystem::exists (path, ec))
    {
        v = {};
        dirty = false;
        return true;
    }

    std::ifstream in (path);
    if (! in)
    {
        error = "Cannot read " + path.string();
        return false;
    }

    Values loaded;
    std::string line;
    while (std::getline (in, line))
    {
        const auto eq = line.find ('=');
        if (eq == std::string::npos)
            continue;
        const std::string key = line.substr (0, eq);
        const std::string value = line.substr (eq + 1);
        uint64_t number = 0;
        const auto [end, err] = std::from_chars (value.data(), value.data() + value.size(), number);
        if (err != std::errc())
            continue;
        if (key == "total")
            loaded.total = number;
        else if (key == "sinceReset")
            loaded.sinceReset = number;
        else if (key == "pinned")
            loaded.pinned = number != 0;
    }
    v = loaded;
    dirty = false;
    return true;
}

bool BeatCounter::save (std::string& error)
{
    Values snapshot;
    {
        std::lock_guard g (lock);
        snapshot = v;
        dirty = false;
    }

    std::error_code ec;
    std::filesystem::create_directories (path.parent_path(), ec);
    const auto temp = std::filesystem::path (path).concat (".tmp");
    {
        std::ofstream out (temp, std::ios::trunc);
        out << "total=" << snapshot.total << "\n"
            << "sinceReset=" << snapshot.sinceReset << "\n"
            << "pinned=" << (snapshot.pinned ? 1 : 0) << "\n";
        if (! out)
        {
            error = "Cannot write " + temp.string();
            std::lock_guard g (lock);
            dirty = true;
            return false;
        }
    }
    std::filesystem::rename (temp, path, ec);
    if (ec)
    {
        error = "Cannot replace " + path.string() + ": " + ec.message();
        std::lock_guard g (lock);
        dirty = true;
        return false;
    }
    return true;
}

bool BeatCounter::saveIfDirty (std::string& error)
{
    {
        std::lock_guard g (lock);
        if (! dirty)
            return true;
    }
    return save (error);
}

void BeatCounter::countBeat()
{
    std::lock_guard g (lock);
    if (! v.pinned)
        ++v.total;
    ++v.sinceReset;
    dirty = true;
}

void BeatCounter::setTotal (uint64_t total)
{
    std::lock_guard g (lock);
    v.total = total;
    dirty = true;
}

void BeatCounter::resetSinceReset()
{
    std::lock_guard g (lock);
    v.sinceReset = 0;
    dirty = true;
}

void BeatCounter::setPinned (bool pinned)
{
    std::lock_guard g (lock);
    v.pinned = pinned;
    dirty = true;
}

BeatCounter::Values BeatCounter::values() const
{
    std::lock_guard g (lock);
    return v;
}
} // namespace bt
