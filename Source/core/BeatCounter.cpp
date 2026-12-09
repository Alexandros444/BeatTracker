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
        count = 0;
        dirty = false;
        return true;
    }

    std::ifstream in (path);
    if (! in)
    {
        error = "Cannot read " + path.string();
        return false;
    }

    uint64_t loaded = 0;
    std::string line;
    while (std::getline (in, line))
    {
        const auto eq = line.find ('=');
        if (eq == std::string::npos || line.substr (0, eq) != "total")
            continue;
        const std::string value = line.substr (eq + 1);
        uint64_t number = 0;
        const auto [end, err] = std::from_chars (value.data(), value.data() + value.size(), number);
        if (err == std::errc())
            loaded = number;
    }
    count = loaded;
    dirty = false;
    return true;
}

bool BeatCounter::save (std::string& error)
{
    uint64_t snapshot = 0;
    {
        std::lock_guard g (lock);
        snapshot = count;
        dirty = false;
    }

    std::error_code ec;
    std::filesystem::create_directories (path.parent_path(), ec);
    const auto temp = std::filesystem::path (path).concat (".tmp");
    {
        std::ofstream out (temp, std::ios::trunc);
        out << "total=" << snapshot << '\n';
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
    ++count;
    dirty = true;
}

uint64_t BeatCounter::total() const
{
    std::lock_guard g (lock);
    return count;
}
} // namespace bt
