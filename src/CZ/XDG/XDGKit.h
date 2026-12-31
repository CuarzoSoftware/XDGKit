#ifndef XDGKIT_H
#define XDGKIT_H

#include <CZ/XDG/XDGIconThemeManager.h>
#include <CZ/XDG/XDGMimeDatabase.h>
#include <filesystem>
#include <memory>
#include <unordered_set>
#include <unordered_map>
#include <chrono>
#include <memory>
#include <vector>

/**
 * @brief Core class.
 *
 * When destroyed, all references to themes and icons are invalidated.
 */
class CZ::XDGKit
{
public:

    /**
     * @brief Configuration options.
     */
    struct Options
    {
        Options() {}

        /**
         * @brief Enables icon theme caching.
         *
         * When set to `true`, icon themes will be loaded from cached files
         * stored in `/var/cache/xdgkit/icon_themes`, if available. This can
         * significantly improve performance.
         *
         * If `false`, the cache files will be ignored, and themes will be loaded directly.
         */
        bool useIconThemesCache { true };

        /**
         * @brief Automatically reload icon themes.
         *
         * Icon themes are reloaded when the cache has changed.
         *
         * @note Cache changes are only checked when `CZ::XDGIconThemeManager::findIcon()` is called.
         *       To manually trigger a check, use `CZ::XDGIconThemeManager::reloadThemes(true)`.
         */
        bool autoReloadCache { true };
    };

    /**
     * @brief Creates a new instance of XDGKit.
     */
    XDGKit(const Options &options = Options()) noexcept;

    /**
     * @brief Creates a new instance of XDGKit.
     *
     * @return A shared pointer to the newly created XDGKit instance. Never `nullptr`.
     */
    static std::shared_ptr<XDGKit> Make(const Options &options = Options()) noexcept;

    /**
     * @brief Provides access to functionality related to icon themes.
     */
    XDGIconThemeManager &iconThemeManager() noexcept
    {
        return m_iconThemeManager;
    }

    /**
     * @brief Retrieves the current user's username.
     */
    const std::string &username() const noexcept
    {
        return m_user;
    }

    /**
     * @brief Retrieves the current user's home directory as an absolute path.
     */
    const std::filesystem::path &homeDir() const noexcept
    {
        return m_homeDir;
    }

    /**
     * @brief Cuarzo's own desktop entries: `$XDG_DATA_HOME/cuarzo/applications`
     *        (`~/.local/share/cuarzo/applications` by default).
     *
     * Searched before every other applications folder (see desktopEntry()), so an entry there
     * overrides the app's installed one in every Cuarzo app, and only in them. The dock keeps there
     * the entries of the apps the user edited (and of pinned apps that had none). May not exist.
     */
    std::filesystem::path cuarzoApplicationsDir() const noexcept;

    /**
     * @brief The folders desktop entries are looked for in, by priority: cuarzoApplicationsDir(),
     *        `$XDG_DATA_HOME/applications` and every `$XDG_DATA_DIRS/applications`.
     *
     * The first entry with an id wins, even if it's a Hidden one. Some may not exist.
     */
    std::vector<std::filesystem::path> applicationDirs() const noexcept;

    /**
     * @brief Retrieves valid absolute paths found in `XDG_DATA_DIRS`.
     */
    const std::vector<std::filesystem::path> &dataDirs() const noexcept
    {
        return m_dataDirs;
    }

    /**
     * @brief Retrieves the configuration options used to create this instance.
     */
    const Options &options() const noexcept
    {
        return m_options;
    }

    /**
     * @brief Finds the desktop entry (.desktop file) of an application.
     *
     * Looks for `<appId>.desktop` (and its lowercase variant, which covers most X11 WM_CLASS based
     * ids) in cuarzoApplicationsDir(), `$XDG_DATA_HOME/applications` and every
     * `$XDG_DATA_DIRS/applications`, in that order. Results, including misses, are cached, but the
     * entry in cuarzoApplicationsDir() is checked on every call (one stat): one created, edited or
     * removed there (e.g. by the dock) is noticed right away by every app. The first file found
     * wins, even if it isn't an application: a `Hidden=true` one (how the spec deletes an app)
     * hides the app's entries in the folders after it.
     *
     * @return The entry, or nullptr if none was found.
     */
    std::shared_ptr<const XDGDesktopEntry> desktopEntry(const std::string &appId) noexcept;

    /**
     * @brief Finds the desktop entry of the app a window belongs to, from the window's app id
     *        (Wayland app_id or X11 WM_CLASS).
     *
     * They usually match the entry's id, but not always: e.g. Electron and Flatpak apps (Discord's
     * windows are "discord", its entry com.discordapp.Discord). In order:
     * 1. The entry whose StartupWMClass is exactly @p windowAppId (checked first, like GNOME and KDE
     *    do: an app's own entry may say so even if another entry has that id).
     * 2. desktopEntry() of @p windowAppId.
     * 3. The entry whose StartupWMClass matches it ignoring case.
     * 4. Guesses, last, for entries that don't say (like GNOME and KDE do), ignoring case: the last part of
     *    the entry's id (io.jor.bugdom's windows may be "Bugdom") or its program's name (Exec, or
     *    the --command of a Flatpak's `flatpak run`).
     *
     * The StartupWMClass of every entry is read once (and again on a miss, at most every 30 s, for
     * apps installed meanwhile). Results, including misses, are cached.
     *
     * @return The entry, or nullptr if none was found.
     * @see desktopEntriesForWindow()
     */
    std::shared_ptr<const XDGDesktopEntry> desktopEntryForWindow(const std::string &windowAppId) noexcept;

    /**
     * @brief Every desktop entry a window with app id @p windowAppId may belong to, the most likely
     *        first (see desktopEntryForWindow()).
     *
     * There may be several: e.g. a Flatpak's entry and a user's own entry for the same app (both
     * declaring the WM class, or one by its id). A dock may prefer the one pinned or running.
     */
    const std::vector<std::shared_ptr<const XDGDesktopEntry>> &desktopEntriesForWindow(const std::string &windowAppId) noexcept;

    /// Drops the cached result of desktopEntry() for @p appId (e.g. its file was just installed),
    /// and those of desktopEntryForWindow().
    void forgetDesktopEntry(const std::string &appId) noexcept;

    /**
     * @brief File types and their default applications (loaded on first use).
     */
    XDGMimeDatabase &mimeDatabase() noexcept { return m_mimeDatabase; }

private:
    friend class XDGIconDirectory;
    friend class XDGIconThemeManager;
    friend class XDGIconTheme;
    friend class XDGIcon;
    friend class XDGTerminal;
    std::string_view saveOrGetString(const std::string &string, bool *inserted = nullptr) noexcept
    {
        if (inserted)
        {
            const auto &it = m_stringPool.insert(string);
            *inserted = it.second;
            return it.first->c_str();
        }

        return m_stringPool.insert(string).first->c_str();
    }
    void initHomeDir() noexcept;
    void rescanDataDirs() noexcept;
    void indexWMClasses() noexcept;
    Options m_options;
    XDGIconThemeManager m_iconThemeManager;
    std::string m_user;
    std::filesystem::path m_homeDir;
    std::vector<std::filesystem::path> m_dataDirs;
    std::unordered_set<std::string> m_stringPool;
    std::unordered_map<std::string, std::shared_ptr<const XDGDesktopEntry>> m_desktopEntries;
    int64_t cuarzoEntryStamp(const std::string &appId) const noexcept;
    XDGMimeDatabase m_mimeDatabase { *this };
    std::unordered_map<std::string, std::vector<std::shared_ptr<const XDGDesktopEntry>>> m_windowEntries; // desktopEntriesForWindow()
    std::vector<std::shared_ptr<const XDGDesktopEntry>> m_wmClassIndex; // Entries with a StartupWMClass
    std::chrono::steady_clock::time_point m_wmClassIndexTime;
    bool m_wmClassIndexed { false };
    std::unordered_map<std::string, int64_t> m_cuarzoEntryStamps; // Of the cached ids (see desktopEntry()). Last: older binaries' inline accessors keep their offsets
    std::vector<std::pair<std::string, std::shared_ptr<const XDGDesktopEntry>>> m_guessIndex; // Lowercased names windows may have (see desktopEntriesForWindow())
};

#endif // XDGKIT_H
