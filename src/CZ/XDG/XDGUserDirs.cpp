#include <CZ/XDG/XDGUserDirs.h>
#include <CZ/Core/Utils/CZConfigFile.h>
#include <CZ/Core/Utils/CZPaths.h>
#include <string>
#include <utility>

using namespace CZ;
namespace fs = std::filesystem;

// Without a / at the end, so they can be compared
static fs::path Normal(const fs::path &path) noexcept
{
    const fs::path normal { path.lexically_normal() };
    return normal.has_filename() || !normal.has_relative_path() ? normal : normal.parent_path();
}

fs::path XDGUserDirs::Get(Folder folder) noexcept
{
    // As in Folder
    static constexpr std::pair<std::string_view, const char*> names[]
    {
        { "XDG_DESKTOP_DIR", "Desktop" },
        { "XDG_DOCUMENTS_DIR", "Documents" },
        { "XDG_DOWNLOAD_DIR", "Downloads" },
        { "XDG_MUSIC_DIR", "Music" },
        { "XDG_PICTURES_DIR", "Pictures" },
        { "XDG_PUBLICSHARE_DIR", "Public" },
        { "XDG_TEMPLATES_DIR", "Templates" },
        { "XDG_VIDEOS_DIR", "Videos" }
    };

    const auto [name, fallback] { names[folder] };
    const fs::path home { Normal(CZPaths::Home()) };

    if (home.empty())
        return {};

    fs::path dir;

    // XDG_DESKTOP_DIR="$HOME/Desktop", for a shell
    CZConfigFile::Read(CZPaths::Config() / "user-dirs.dirs", [&](std::string_view, std::string_view key, const std::string &value) {
        if (key != name)
            return;

        const bool quoted { value.size() >= 2 && value.front() == '"' && value.back() == '"' };
        const std::string text { quoted ? value.substr(1, value.size() - 2) : value };
        std::string path;

        for (size_t i = 0; i < text.size(); i++)
            path += text[i == text.size() - 1 || text[i] != '\\' ? i : ++i];

        if (path == "$HOME" || path.starts_with("$HOME/"))
            dir = home / path.substr(path.size() > 5 ? 6 : 5);
        else if (path.starts_with('/'))
            dir = path;
    });

    dir = Normal(dir);
    return dir.empty() || dir == home ? home / fallback : dir;
}
