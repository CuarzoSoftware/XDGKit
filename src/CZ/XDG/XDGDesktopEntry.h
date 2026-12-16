#ifndef XDGDESKTOPENTRY_H
#define XDGDESKTOPENTRY_H

#include <CZ/XDG/XDG.h>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

/**
 * @brief The subset of a desktop entry (freedesktop Desktop Entry Specification) used to present
 *        and launch applications.
 *
 * @see XDGKit::desktopEntry()
 */
class CZ::XDGDesktopEntry
{
public:
    /// An "Additional application action" (`[Desktop Action <id>]` group listed in `Actions=`).
    struct Action
    {
        std::string id;
        std::string name;   ///< Localized
        std::string exec;   ///< Raw Exec value (may be empty for D-Bus activatable apps)
    };

    std::filesystem::path path;
    std::string id;         ///< Desktop file id (basename without ".desktop")
    std::string name;       ///< Localized Name
    std::string icon;       ///< Icon (theme icon name or absolute path)
    std::string exec;       ///< Raw Exec value
    bool dbusActivatable { false };
    bool noDisplay { false };           ///< NoDisplay: hidden from menus, but still usable to open files
    std::vector<std::string> mimeTypes; ///< MimeType: types the app can open
    std::vector<Action> actions;
    std::string startupWMClass;         ///< StartupWMClass: the app id (WM class) of its windows, if it isn't its id

    /// PrefersNonDefaultGPU (or X-KDE-RunOnDiscreteGpu): launched on XDGGPU::NonDefault() if there's
    /// one (e.g. games, on laptops with dedicated graphics), unless a card is given to launch().
    bool prefersNonDefaultGPU { false };

    /**
     * @brief Loads a desktop entry file.
     *
     * @return The entry, or nullptr if it can't be read, isn't of type Application or is Hidden.
     */
    static std::shared_ptr<XDGDesktopEntry> Load(const std::filesystem::path &path) noexcept;

    /**
     * @brief Launches the application (its Exec key), detached.
     *
     * @return true if the process was spawned.
     */
    bool launch() const noexcept { return launch(exec); }

    /**
     * @brief Launches the application on the graphics card @p gpu (see XDGGPU), whatever it prefers
     *        (e.g. "Open Using <card>" in a dock's menu).
     */
    bool launch(const XDGGPU &gpu) const noexcept { return launch(exec, {}, &gpu); }

    /**
     * @brief Launches @p exec (an Exec value, e.g. an action's), detached, expanding or removing its
     *        field codes. No files or URLs are passed.
     *
     * @return true if the process was spawned.
     */
    bool launch(const std::string &exec) const noexcept { return launch(exec, {}); }

    /**
     * @brief Launches @p exec passing it @p files (absolute paths), detached.
     *
     * %F / %U receive every file; %f / %u a single one, so the app is launched once per file. If
     * the Exec value takes no files they're not passed.
     *
     * @param gpu The graphics card it renders with (started with XDGGPU::environment). nullptr:
     *            the default one, or XDGGPU::NonDefault() if it asks for it (prefersNonDefaultGPU).
     *
     * @param activationToken An xdg-activation token that lets it take the focus (the app may be
     *            already running), passed in its environment (`XDG_ACTIVATION_TOKEN`). Empty: none.
     *
     * @return true if (every) process was spawned.
     */
    bool launch(const std::string &exec, const std::vector<std::filesystem::path> &files, const XDGGPU *gpu = nullptr,
                const std::string &activationToken = {}) const noexcept;

    /// Opens @p files with the application (its Exec key). See launch().
    bool open(const std::vector<std::filesystem::path> &files) const noexcept { return launch(exec, files); }

    /**
     * @brief Launches apps in their own systemd user scope (process-wide, off by default).
     *
     * With a @p launcher name (e.g. "cuarzo"), launch() and open() run the app through
     * `systemd-run --user --scope` in a unit named `app-<launcher>-<id>-<random>.scope`, following
     * systemd's desktop environment conventions. The unit stays active until the app's last process
     * exits, so docks and task managers can tell the app is running even with no windows (e.g. a
     * music player or a chat app hidden to the tray), see ScopeAppId().
     *
     * Without a systemd user manager (or `systemd-run`) apps are spawned directly, as with an empty
     * @p launcher.
     */
    static void SetScopeLauncher(const std::string &launcher) noexcept;

    /// See SetScopeLauncher() (empty: apps aren't launched in a scope).
    static const std::string &ScopeLauncher() noexcept;

    /**
     * @brief The app id (desktop file id) of an app's systemd unit, or an empty string if
     *        @p unit isn't one.
     *
     * Units named `app[-<launcher>]-<id>-<random>.scope` or `app[-<launcher>]-<id>[@<random>].service`
     * (systemd's desktop environment conventions, used by Flatpak, GNOME, KDE and
     * SetScopeLauncher()), with `\xNN` escapes (e.g. `\x2d` for a dash in the id) decoded.
     */
    static std::string ScopeAppId(std::string_view unit) noexcept;

    /// Whether the app declares it can open @p mimeType (exactly, no subclasses).
    bool supportsMimeType(const std::string &mimeType) const noexcept;
};

#endif // XDGDESKTOPENTRY_H
