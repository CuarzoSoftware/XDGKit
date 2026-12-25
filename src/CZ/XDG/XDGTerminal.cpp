#include <CZ/XDG/XDGTerminal.h>
#include <CZ/XDG/XDGDesktopEntry.h>
#include <CZ/XDG/XDGINI.h>
#include <CZ/XDG/XDGKit.h>
#include <CZ/XDG/XDGLog.h>
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <unordered_set>
#include <unistd.h>

using namespace CZ;
namespace fs = std::filesystem;

static constexpr const char *ListName { "xdg-terminals.list" };

static std::string Lower(std::string s) noexcept
{
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c){ return std::tolower(c); });
    return s;
}

static std::string Trim(const std::string &s) noexcept
{
    const auto b { s.find_first_not_of(" \t\r\n") };
    return b == std::string::npos ? std::string {} : s.substr(b, s.find_last_not_of(" \t\r\n") - b + 1);
}

static std::vector<std::string> SplitEnv(const char *var, const char *fallback) noexcept
{
    const char *env { getenv(var) };
    std::istringstream stream { env && env[0] ? env : fallback };
    std::vector<std::string> out;

    for (std::string item; std::getline(stream, item, ':');)
        if (!item.empty())
            out.emplace_back(item);

    return out;
}

static fs::path ConfigHome(const XDGKit &kit) noexcept
{
    if (const char *config { getenv("XDG_CONFIG_HOME") }; config && config[0] == '/')
        return config;

    return kit.homeDir().empty() ? fs::path {} : kit.homeDir() / ".config";
}

// The names of the lists in each folder, by priority
static std::vector<std::string> ListNames() noexcept
{
    std::vector<std::string> names;

    for (const auto &desktop : SplitEnv("XDG_CURRENT_DESKTOP", ""))
        if (desktop.find('/') == std::string::npos)
            names.emplace_back(Lower(desktop) + "-" + ListName);

    names.emplace_back(ListName);
    return names;
}

// The desktop file id in a line of a list, without ".desktop" (and without the action it may have,
// after a colon). Empty: a comment, a directive or an excluded one.
static std::string LineId(const std::string &text) noexcept
{
    std::string line { Trim(text) };
    line = Trim(line.substr(0, line.find('#')));

    if (line.empty() || line[0] == '/' || line[0] == '-')
        return {};

    if (line[0] == '+')
        line.erase(0, 1);

    line = line.substr(0, line.find(':'));
    return line.ends_with(".desktop") ? line.substr(0, line.size() - 8) : std::string {};
}

// The Desktop Entry spec's TryExec: whether the program is there
static bool InPath(const std::string &program) noexcept
{
    if (program.empty())
        return true;

    if (program[0] == '/')
        return access(program.c_str(), X_OK) == 0;

    for (const auto &dir : SplitEnv("PATH", "/usr/local/bin:/usr/bin:/bin"))
        if (access((dir + "/" + program).c_str(), X_OK) == 0)
            return true;

    return false;
}

std::vector<std::shared_ptr<const XDGDesktopEntry>> XDGTerminal::List(XDGKit &kit) noexcept
{
    std::vector<std::shared_ptr<const XDGDesktopEntry>> terminals;
    std::unordered_set<std::string> seen; // The first file with an id wins (even a Hidden one)

    for (const auto &dir : kit.applicationDirs())
    {
        std::error_code ec;

        for (fs::directory_iterator it { dir, ec }, end; !ec && it != end; it.increment(ec))
        {
            const fs::path &file { it->path() };

            if (file.extension() != ".desktop" || !seen.insert(file.filename().string()).second)
                continue;

            const auto ini { XDGINI::LoadFile(file) };
            const auto main { ini->find("Desktop Entry") };

            if (main == ini->end())
                continue;

            const auto value = [&main](const char *key) {
                const auto v { main->second.find(key) };
                return v != main->second.end() ? v->second : std::string {};
            };

            if ((";" + value("Categories") + ";").find(";TerminalEmulator;") == std::string::npos || !InPath(value("TryExec")))
                continue;

            const auto entry { XDGDesktopEntry::Load(file) };

            // Foot's server has no windows of its own
            if (entry && !entry->noDisplay && !entry->exec.empty() && !entry->exec.ends_with(" --server"))
                terminals.emplace_back(entry);
        }
    }

    std::sort(terminals.begin(), terminals.end(), [](const auto &a, const auto &b){
        const std::string nameA { Lower(a->name) }, nameB { Lower(b->name) };
        return nameA != nameB ? nameA < nameB : a->id < b->id;
    });

    return terminals;
}

std::shared_ptr<const XDGDesktopEntry> XDGTerminal::Default(XDGKit &kit) noexcept
{
    const auto terminals { List(kit) };

    const auto find = [&terminals](const std::string &id) -> std::shared_ptr<const XDGDesktopEntry> {
        const auto it { std::find_if(terminals.begin(), terminals.end(), [&id](const auto &t){ return t->id == id; }) };
        return it != terminals.end() ? *it : nullptr;
    };

    std::vector<fs::path> dirs;

    if (const fs::path config { ConfigHome(kit) }; !config.empty())
        dirs.emplace_back(config);

    for (const auto &dir : SplitEnv("XDG_CONFIG_DIRS", "/etc/xdg"))
        dirs.emplace_back(dir);

    for (const auto &dir : kit.dataDirs())
        dirs.emplace_back(dir / "xdg-terminal-exec");

    for (const auto &dir : dirs)
    {
        for (const auto &name : ListNames())
        {
            std::ifstream file { dir / name };

            for (std::string line; std::getline(file, line);)
                if (const std::string id { LineId(line) }; !id.empty())
                    if (auto terminal { find(id) })
                        return terminal;
        }
    }

    // Never chosen
    for (const char *id : { "foot", "org.gnome.Ptyxis", "org.gnome.Console", "org.gnome.Terminal", "org.kde.konsole", "kitty",
                            "com.mitchellh.ghostty", "Alacritty", "org.wezfurlong.wezterm", "xfce4-terminal", "qterminal" })
        if (auto terminal { find(id) })
            return terminal;

    return terminals.empty() ? nullptr : terminals.front();
}

bool XDGTerminal::SetDefault(XDGKit &kit, const std::string &id) noexcept
{
    const fs::path dir { ConfigHome(kit) };

    if (dir.empty() || id.empty() || id.find_first_of("/\n") != std::string::npos)
        return false;

    // The one that counts: the first there is
    std::error_code ec;
    fs::path path { dir / ListName };

    for (const auto &name : ListNames())
    {
        if (fs::exists(dir / name, ec))
        {
            path = dir / name;
            break;
        }
    }

    // A link (e.g. to a dotfiles folder) is kept: what it points to is written
    if (const fs::path target { fs::canonical(path, ec) }; !ec)
        path = target;

    // The rest of it is kept. The new one goes before the first one listed (after e.g. a comment)
    std::vector<std::string> lines;
    size_t at { std::string::npos };

    {
        std::ifstream file { path };

        for (std::string line; std::getline(file, line);)
        {
            const std::string listed { LineId(line) };

            if (listed == id)
                continue;

            if (!listed.empty() && at == std::string::npos)
                at = lines.size();

            lines.emplace_back(line);
        }
    }

    lines.insert(at == std::string::npos ? lines.end() : lines.begin() + std::ptrdiff_t(at), id + ".desktop");

    // Written aside and renamed: nobody reads half of it
    fs::create_directories(path.parent_path(), ec);
    const fs::path tmp { fs::path(path).concat(".tmp") };
    bool written;

    {
        std::ofstream file { tmp, std::ios::trunc };

        for (const auto &line : lines)
            file << line << "\n";

        file.close();
        written = !file.fail();
    }

    if (written)
    {
        fs::rename(tmp, path, ec);

        if (!ec)
            return true;
    }

    XDGLog(CZError, CZLN, "Can't save the default terminal in {}", path.string());
    fs::remove(tmp, ec);
    return false;
}

// As an argument of an Exec value
static std::string Quoted(const std::string &arg) noexcept
{
    std::string out { "\"" };

    for (const char c : arg)
    {
        if (std::strchr("\"`$\\", c))
            out += '\\';
        else if (c == '%')
            out += '%';

        out += c;
    }

    return out + "\"";
}

std::string XDGTerminal::ExecIn(const XDGDesktopEntry &terminal, const fs::path &dir) noexcept
{
    std::string options, dirOption;

    // The ones whose entries may not say it
    static constexpr struct { const char *id, *options, *dirOption; } Known[]
    {
        { "org.gnome.Ptyxis",      " --new-window", "--working-directory=" }, // Ignored without --new-window
        { "app.devsuite.Ptyxis",   " --new-window", "--working-directory=" },
        { "org.gnome.Terminal",    "",              "--working-directory=" },
        { "org.gnome.Console",     "",              "--working-directory=" },
        { "org.kde.konsole",       "",              "--workdir" },
        { "xfce4-terminal",        "",              "--working-directory=" },
        { "com.mitchellh.ghostty", "",              "--working-directory=" },
        { "footclient",            "",              "--working-directory=" },
    };

    for (const auto &known : Known)
    {
        if (terminal.id == known.id)
        {
            options = known.options;
            dirOption = known.dirOption;
        }
    }

    if (dirOption.empty())
    {
        const auto ini { XDGINI::LoadFile(terminal.path) };

        if (const auto main { ini->find("Desktop Entry") }; main != ini->end())
            if (const auto arg { main->second.find("X-TerminalArgDir") }; arg != main->second.end())
                dirOption = arg->second;
    }

    std::string exec { "env " + Quoted("--chdir=" + dir.string()) + " " + terminal.exec + options };

    if (dirOption.ends_with('='))
        exec += " " + Quoted(dirOption + dir.string());
    else if (!dirOption.empty())
        exec += " " + Quoted(dirOption) + " " + Quoted(dir.string());

    return exec;
}
