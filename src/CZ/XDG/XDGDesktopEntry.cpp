#include <CZ/XDG/XDGDesktopEntry.h>
#include <CZ/XDG/XDGGPU.h>
#include <CZ/XDG/XDGINI.h>
#include <CZ/XDG/XDGKit.h>
#include <CZ/XDG/XDGLog.h>
#include <CZ/Core/Utils/CZProcess.h>
#include <algorithm>
#include <sstream>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <random>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>

using namespace CZ;
namespace fs = std::filesystem;
using Section = XDGMap<std::string, std::string>;

// Locale suffixes to try for localized keys, most specific first (e.g. "es_CL.UTF-8" -> es_CL, es).
static const std::vector<std::string> &LocaleKeys() noexcept
{
    static const std::vector<std::string> keys { []{
        std::vector<std::string> keys;
        const char *env { nullptr };

        for (const char *var : { "LC_ALL", "LC_MESSAGES", "LANG" })
            if ((env = getenv(var)) && env[0] != '\0')
                break;

        if (!env || env[0] == '\0')
            return keys;

        std::string locale { env };
        locale = locale.substr(0, locale.find_first_of(".@"));

        if (locale.empty() || locale == "C" || locale == "POSIX")
            return keys;

        keys.emplace_back(locale);

        if (const auto underscore { locale.find('_') }; underscore != std::string::npos)
            keys.emplace_back(locale.substr(0, underscore));

        return keys;
    }() };

    return keys;
}

static std::string Value(const Section &section, const std::string &key) noexcept
{
    auto it { section.find(key) };
    return it != section.end() ? it->second : std::string {};
}

static std::string LocalizedValue(const Section &section, const std::string &key) noexcept
{
    for (const auto &locale : LocaleKeys())
        if (auto value { Value(section, key + "[" + locale + "]") }; !value.empty())
            return value;

    return Value(section, key);
}

// Splits a ';'-separated string list (Desktop Entry spec "string(s)" type).
static std::vector<std::string> SplitList(const std::string &list) noexcept
{
    std::vector<std::string> out;
    std::string cur;

    for (size_t i = 0; i < list.size(); i++)
    {
        if (list[i] == '\\' && i + 1 < list.size() && list[i + 1] == ';')
            cur += list[++i];
        else if (list[i] == ';')
        {
            if (!cur.empty()) out.emplace_back(std::move(cur));
            cur.clear();
        }
        else
            cur += list[i];
    }

    if (!cur.empty())
        out.emplace_back(std::move(cur));

    return out;
}

std::shared_ptr<XDGDesktopEntry> XDGDesktopEntry::Load(const fs::path &file) noexcept
{
    auto ini { XDGINI::LoadFile(file) };
    auto main { ini->find("Desktop Entry") };

    if (main == ini->end() || Value(main->second, "Type") != "Application" || Value(main->second, "Hidden") == "true")
        return {};

    auto entry { std::make_shared<XDGDesktopEntry>() };
    entry->path = file;
    entry->id = file.stem().string();
    entry->name = LocalizedValue(main->second, "Name");
    entry->icon = Value(main->second, "Icon");
    entry->exec = Value(main->second, "Exec");
    entry->dbusActivatable = Value(main->second, "DBusActivatable") == "true";
    entry->noDisplay = Value(main->second, "NoDisplay") == "true";
    entry->startupWMClass = Value(main->second, "StartupWMClass");
    entry->prefersNonDefaultGPU = Value(main->second, "PrefersNonDefaultGPU") == "true" ||
                                  Value(main->second, "X-KDE-RunOnDiscreteGpu") == "true";
    entry->mimeTypes = SplitList(Value(main->second, "MimeType"));

    for (const auto &id : SplitList(Value(main->second, "Actions")))
    {
        auto group { ini->find("Desktop Action " + id) };

        if (group == ini->end())
            continue;

        Action action { id, LocalizedValue(group->second, "Name"), Value(group->second, "Exec") };

        if (!action.name.empty() && (entry->dbusActivatable || !action.exec.empty()))
            entry->actions.emplace_back(std::move(action));
    }

    return entry;
}

static std::string Lowercase(std::string str) noexcept
{
    std::transform(str.begin(), str.end(), str.begin(), [](unsigned char c){ return std::tolower(c); });
    return str;
}

fs::path XDGKit::cuarzoApplicationsDir() const noexcept
{
    if (const char *dataHome { getenv("XDG_DATA_HOME") }; dataHome && dataHome[0] == '/')
        return fs::path(dataHome) / "cuarzo/applications";

    return homeDir().empty() ? fs::path {} : homeDir() / ".local/share/cuarzo/applications";
}

// When the entry in cuarzoApplicationsDir() was modified (-1: there's none)
int64_t XDGKit::cuarzoEntryStamp(const std::string &appId) const noexcept
{
    const fs::path dir { cuarzoApplicationsDir() };

    if (dir.empty())
        return -1;

    for (const auto &candidate : { appId, Lowercase(appId) })
    {
        std::error_code ec;
        const auto time { fs::last_write_time(dir / (candidate + ".desktop"), ec) };

        if (!ec)
            return int64_t(time.time_since_epoch().count());
    }

    return -1;
}

std::vector<fs::path> XDGKit::applicationDirs() const noexcept
{
    std::vector<fs::path> dirs;

    if (const fs::path cuarzo { cuarzoApplicationsDir() }; !cuarzo.empty())
        dirs.emplace_back(cuarzo);

    if (const char *dataHome { getenv("XDG_DATA_HOME") }; dataHome && dataHome[0] == '/')
        dirs.emplace_back(fs::path(dataHome) / "applications");
    else if (!homeDir().empty())
        dirs.emplace_back(homeDir() / ".local/share/applications");

    for (const auto &dir : dataDirs())
        dirs.emplace_back(dir / "applications");

    return dirs;
}

std::shared_ptr<const XDGDesktopEntry> XDGKit::desktopEntry(const std::string &appId) noexcept
{
    if (appId.empty() || appId.find('/') != std::string::npos)
        return {};

    const int64_t stamp { cuarzoEntryStamp(appId) };

    if (auto it { m_desktopEntries.find(appId) }; it != m_desktopEntries.end())
    {
        if (m_cuarzoEntryStamps[appId] == stamp)
            return it->second;

        // Cuarzo's entry was created, edited or removed (see cuarzoApplicationsDir())
        forgetDesktopEntry(appId);
    }

    m_cuarzoEntryStamps[appId] = stamp;
    const std::vector<fs::path> dirs { applicationDirs() };
    const std::string lower { Lowercase(appId) };

    std::shared_ptr<const XDGDesktopEntry> entry;

    // The first file with the id wins, even if it isn't loaded: a Hidden one (the spec's way to
    // delete an app, e.g. a user's copy masking the system's) hides the app, not the next one
    bool found { false };

    for (const auto &dir : dirs)
    {
        for (const auto &candidate : { appId, lower })
        {
            std::error_code ec;
            const fs::path file { dir / (candidate + ".desktop") };

            if (!fs::is_regular_file(file, ec))
                continue;

            entry = XDGDesktopEntry::Load(file);
            found = true;
            break;
        }

        if (found)
            break;
    }

    m_desktopEntries[appId] = entry;
    return entry;
}

void XDGKit::forgetDesktopEntry(const std::string &appId) noexcept
{
    m_desktopEntries.erase(appId);

    // Its StartupWMClass may be new too
    m_windowEntries.clear();
    m_wmClassIndex.clear();
    m_wmClassIndexed = false;
}

// Names an entry's windows may have when it doesn't say (StartupWMClass), lowercased: the last part
// of its id ("io.jor.bugdom": "bugdom") and its program's name ("/usr/bin/foo %F": "foo", "flatpak
// run --command=Bugdom io.jor.bugdom": "bugdom")
static std::vector<std::string> WindowGuesses(const XDGDesktopEntry &entry) noexcept
{
    std::vector<std::string> guesses;
    const auto add { [&guesses](std::string name){
        name = Lowercase(name);

        if (!name.empty() && std::find(guesses.begin(), guesses.end(), name) == guesses.end())
            guesses.emplace_back(std::move(name));
    } };

    add(entry.id.substr(entry.id.find_last_of('.') == std::string::npos ? 0 : entry.id.find_last_of('.') + 1));

    // Its program: the first word not setting a variable (e.g. "env FOO=1 foo"), without quotes
    std::istringstream words { entry.exec };
    std::string word, program;
    bool flatpak { false };

    while (words >> word)
    {
        if (!word.empty() && (word.front() == '"' || word.front() == '\''))
            word = word.substr(1);

        if (!word.empty() && (word.back() == '"' || word.back() == '\''))
            word.pop_back();

        if (flatpak)
        {
            if (word.starts_with("--command="))
                program = word.substr(10);
            continue;
        }

        if (!program.empty() || word.empty() || word.find('=') != std::string::npos)
            continue;

        const std::string base { fs::path(word).filename().string() };

        if (base == "env")
            continue;

        if (base == "flatpak")
        {
            flatpak = true;
            continue;
        }

        program = base;
        break;
    }

    // Interpreters and launchers say nothing about the app
    static const char *generic[] { "sh", "bash", "python", "python3", "java", "wine", "mono", "snap", "gtk-launch", "xdg-open" };

    if (!program.empty() && std::none_of(std::begin(generic), std::end(generic), [&program](const char *g){ return program == g; }))
        add(fs::path(program).filename().string());

    return guesses;
}

void XDGKit::indexWMClasses() noexcept
{
    m_wmClassIndex.clear();
    m_guessIndex.clear();
    m_windowEntries.clear(); // Misses included: they may match now
    m_wmClassIndexed = true;
    m_wmClassIndexTime = std::chrono::steady_clock::now();

    // The first file with an id wins (like desktopEntry()): a user's entry (even Hidden) masks the
    // system's
    std::unordered_set<std::string> seen;

    for (const auto &dir : applicationDirs())
    {
        std::error_code ec;

        for (const auto &file : fs::directory_iterator(dir, ec))
        {
            if (file.path().extension() != ".desktop" || !seen.insert(file.path().stem().string()).second)
                continue;

            if (!file.is_regular_file(ec))
                continue;

            auto entry { XDGDesktopEntry::Load(file.path()) };

            if (!entry)
                continue;

            if (!entry->startupWMClass.empty())
                m_wmClassIndex.emplace_back(entry);

            for (auto &guess : WindowGuesses(*entry))
                m_guessIndex.emplace_back(std::move(guess), entry);
        }
    }
}

const std::vector<std::shared_ptr<const XDGDesktopEntry>> &XDGKit::desktopEntriesForWindow(const std::string &windowAppId) noexcept
{
    static const std::vector<std::shared_ptr<const XDGDesktopEntry>> none;

    if (windowAppId.empty())
        return none;

    if (auto it { m_windowEntries.find(windowAppId) }; it != m_windowEntries.end())
        return it->second;

    // Apps installed meanwhile: indexed again on a miss (not too often)
    static constexpr std::chrono::seconds ReindexInterval { 30 };

    if (!m_wmClassIndexed)
        indexWMClasses();

    const auto lookup { [this, &windowAppId]{
        std::vector<std::shared_ptr<const XDGDesktopEntry>> entries;
        const auto add { [&entries](const std::shared_ptr<const XDGDesktopEntry> &entry){
            if (entry && std::none_of(entries.begin(), entries.end(), [&entry](const auto &e){ return e->id == entry->id; }))
                entries.emplace_back(entry);
        } };

        // 1. Entries declaring it exactly (e.g. com.discordapp.Discord's StartupWMClass=discord,
        //    even if there's a discord.desktop): what GNOME and KDE check first too
        for (const auto &entry : m_wmClassIndex)
            if (entry->startupWMClass == windowAppId)
                add(entry);

        // 2. The entry with that id
        add(desktopEntry(windowAppId));

        // 3. Declaring it with another case (X11 WM classes are usually capitalized)
        const std::string lower { Lowercase(windowAppId) };

        for (const auto &entry : m_wmClassIndex)
            if (Lowercase(entry->startupWMClass) == lower)
                add(entry);

        // 4. Guesses, for entries that don't say (see WindowGuesses()), the least likely: e.g. a
        //    Flatpak's whose windows are named after its program, even if an entry made for them
        //    claims them too (a dock may prefer the one pinned)
        for (const auto &[guess, entry] : m_guessIndex)
            if (guess == lower && entry->startupWMClass.empty() && !entry->noDisplay) // Not helpers (e.g. kitty-open)
                add(entry);

        return entries;
    } };

    auto entries { lookup() };

    if (entries.empty() && std::chrono::steady_clock::now() - m_wmClassIndexTime > ReindexInterval)
    {
        indexWMClasses();
        m_desktopEntries.erase(windowAppId);
        entries = lookup();
    }

    return m_windowEntries[windowAppId] = std::move(entries);
}

std::shared_ptr<const XDGDesktopEntry> XDGKit::desktopEntryForWindow(const std::string &windowAppId) noexcept
{
    const auto &entries { desktopEntriesForWindow(windowAppId) };
    return entries.empty() ? nullptr : entries.front();
}

// Splits an Exec value into arguments (Desktop Entry spec quoting rules) and expands field codes.
static std::vector<std::string> ExecArgs(const XDGDesktopEntry &entry, const std::string &exec, const std::vector<fs::path> &files) noexcept
{
    std::vector<std::string> args;
    std::string cur;
    bool inArg { false }, quoted { false };

    for (size_t i = 0; i < exec.size(); i++)
    {
        const char c { exec[i] };

        if (quoted)
        {
            if (c == '\\' && i + 1 < exec.size() && std::strchr("\"`$\\", exec[i + 1]))
                cur += exec[++i];
            else if (c == '"')
                quoted = false;
            else
                cur += c;
        }
        else if (c == '"')
            quoted = inArg = true;
        else if (c == ' ' || c == '\t')
        {
            if (inArg) args.emplace_back(std::move(cur));
            cur.clear();
            inArg = false;
        }
        else
        {
            cur += c;
            inArg = true;
        }
    }

    if (inArg)
        args.emplace_back(std::move(cur));

    std::vector<std::string> out;

    for (const auto &arg : args)
    {
        if (arg == "%i") { if (!entry.icon.empty()) { out.emplace_back("--icon"); out.emplace_back(entry.icon); } continue; }

        // A list of files is only allowed as a standalone argument.
        if (arg == "%F" || arg == "%U")
        {
            for (const auto &file : files)
                out.emplace_back(file.string());
            continue;
        }

        std::string expanded;
        bool drop { false };

        for (size_t i = 0; i < arg.size(); i++)
        {
            if (arg[i] != '%' || i + 1 >= arg.size()) { expanded += arg[i]; continue; }

            switch (arg[++i])
            {
            case '%': expanded += '%'; break;
            case 'c': expanded += entry.name; break;
            case 'k': expanded += entry.path.string(); break;
            // A single file (the caller passes at most one, see launch()). Without files, an
            // argument consisting only of the code is removed.
            case 'f': case 'u':
                if (!files.empty()) expanded += files.front().string();
                else if (arg.size() == 2) drop = true;
                break;
            case 'F': case 'U': if (arg.size() == 2) drop = true; break;
            default: break; // Deprecated / unknown codes are removed
            }
        }

        if (!drop)
            out.emplace_back(std::move(expanded));
    }

    return out;
}

bool XDGDesktopEntry::supportsMimeType(const std::string &mimeType) const noexcept
{
    return std::find(mimeTypes.begin(), mimeTypes.end(), mimeType) != mimeTypes.end();
}

// Whether an Exec value takes a single file (%f / %u) rather than a list (or none).
static bool TakesSingleFile(const std::string &exec) noexcept
{
    for (size_t i = 0; i + 1 < exec.size(); i++)
    {
        if (exec[i] != '%')
            continue;

        const char code { exec[++i] };

        if (code == 'F' || code == 'U')
            return false;

        if (code == 'f' || code == 'u')
            return true;
    }

    return false;
}

static bool Spawn(const XDGDesktopEntry &entry, const std::string &exec, const std::vector<fs::path> &files, const XDGGPU *gpu, const std::string &activationToken) noexcept;

/* ------------------------------------- systemd scopes ------------------------------------- */

static std::string &ScopeLauncherRef() noexcept
{
    static std::string launcher;
    return launcher;
}

void XDGDesktopEntry::SetScopeLauncher(const std::string &launcher) noexcept
{
    ScopeLauncherRef() = launcher;
}

const std::string &XDGDesktopEntry::ScopeLauncher() noexcept
{
    return ScopeLauncherRef();
}

// A systemd user manager is running and systemd-run is installed (checked on each launch: cheap)
static bool CanLaunchInScope() noexcept
{
    const char *runtime { getenv("XDG_RUNTIME_DIR") };
    struct stat st;

    if (!runtime || runtime[0] != '/' || stat((std::string(runtime) + "/systemd/private").c_str(), &st) != 0)
        return false;

    const char *path { getenv("PATH") };
    std::string_view dirs { path && path[0] ? path : "/usr/local/bin:/usr/bin:/bin" };

    while (!dirs.empty())
    {
        const size_t colon { dirs.find(':') };
        const std::string_view dir { dirs.substr(0, colon) };

        if (!dir.empty() && access((std::string(dir) + "/systemd-run").c_str(), X_OK) == 0)
            return true;

        if (colon == std::string_view::npos)
            break;

        dirs.remove_prefix(colon + 1);
    }

    return false;
}

// A component of a unit name: anything but [A-Za-z0-9:_.] as \xNN (dashes separate the components)
static std::string UnitEscape(std::string_view str) noexcept
{
    static constexpr const char *hex { "0123456789abcdef" };
    std::string out;

    for (const unsigned char c : str)
    {
        if (std::isalnum(c) || c == ':' || c == '_' || c == '.')
            out += char(c);
        else
        {
            out += "\\x";
            out += hex[c >> 4];
            out += hex[c & 0xF];
        }
    }

    return out;
}

static std::string UnitUnescape(std::string_view str) noexcept
{
    std::string out;

    for (size_t i = 0; i < str.size(); i++)
    {
        if (str[i] == '\\' && i + 3 < str.size() && str[i + 1] == 'x' &&
            std::isxdigit((unsigned char)str[i + 2]) && std::isxdigit((unsigned char)str[i + 3]))
        {
            out += char(std::stoi(std::string(str.substr(i + 2, 2)), nullptr, 16));
            i += 3;
        }
        else
            out += str[i];
    }

    return out;
}

std::string XDGDesktopEntry::ScopeAppId(std::string_view unit) noexcept
{
    if (!unit.starts_with("app-"))
        return {};

    unit.remove_prefix(4);

    if (unit.ends_with(".scope"))
    {
        // -<random> (required for scopes)
        unit.remove_suffix(6);
        const size_t dash { unit.rfind('-') };

        if (dash == std::string_view::npos)
            return {};

        unit = unit.substr(0, dash);
    }
    else if (unit.ends_with(".service"))
    {
        // @<random> (optional for services)
        unit.remove_suffix(8);

        if (const size_t at { unit.find('@') }; at != std::string_view::npos)
            unit = unit.substr(0, at);
    }
    else
        return {};

    // <launcher>- (optional, the id has no unescaped dashes)
    if (const size_t dash { unit.find('-') }; dash != std::string_view::npos)
        unit.remove_prefix(dash + 1);

    // Still a dash: not following the convention
    if (unit.empty() || unit.find('-') != std::string_view::npos)
        return {};

    return UnitUnescape(unit);
}

bool XDGDesktopEntry::launch(const std::string &exec, const std::vector<fs::path> &files, const XDGGPU *gpu, const std::string &activationToken) const noexcept
{
    // Not chosen: the one it asks for, if any (the default one needs nothing)
    if (!gpu && prefersNonDefaultGPU)
        gpu = XDGGPU::NonDefault();

    // One instance per file for apps that take a single one.
    if (files.size() > 1 && TakesSingleFile(exec))
    {
        bool ok { true };

        for (const auto &file : files)
            ok = Spawn(*this, exec, { file }, gpu, activationToken) && ok;

        return ok;
    }

    return Spawn(*this, exec, files, gpu, activationToken);
}

static bool Spawn(const XDGDesktopEntry &entry, const std::string &exec, const std::vector<fs::path> &files, const XDGGPU *gpu, const std::string &activationToken) noexcept
{
    auto args { ExecArgs(entry, exec, files) };

    if (args.empty())
        return false;

    // On a graphics card: started through env(1) with what selects it (see XDGGPU). Inside its
    // scope below, so the app's processes (not env's) are the unit's
    if (gpu && !gpu->environment.empty())
    {
        std::vector<std::string> with { "env" };

        for (const auto &[name, value] : gpu->environment)
            with.emplace_back(name + "=" + value);

        with.insert(with.end(), std::make_move_iterator(args.begin()), std::make_move_iterator(args.end()));
        args = std::move(with);
    }

    // In its own systemd scope (see SetScopeLauncher()): running as long as any of its processes is
    if (const std::string &launcher { XDGDesktopEntry::ScopeLauncher() }; !launcher.empty() && CanLaunchInScope())
    {
        std::vector<std::string> scoped {
            "systemd-run", "--user", "--scope", "--quiet", "--collect",
            "--unit=app-" + UnitEscape(launcher) + "-" + UnitEscape(entry.id) + "-" + std::to_string(std::random_device{}()),
            "--description=" + (entry.name.empty() ? entry.id : entry.name),
            "--" };

        scoped.insert(scoped.end(), std::make_move_iterator(args.begin()), std::make_move_iterator(args.end()));
        args = std::move(scoped);
    }

    XDGLog(CZDebug, CZLN, "Launching {}{}: {}", entry.id, gpu ? " on " + gpu->name : std::string {}, exec);

    // Started from a background thread: never blocks the caller (e.g. a dock)
    std::vector<std::string> environment;

    if (!activationToken.empty())
        environment.emplace_back("XDG_ACTIVATION_TOKEN=" + activationToken);

    return CZProcess::SpawnDetached(std::move(args), std::move(environment));
}
