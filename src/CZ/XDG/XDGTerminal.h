#ifndef XDGTERMINAL_H
#define XDGTERMINAL_H

#include <CZ/XDG/XDG.h>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

/**
 * @brief The terminal emulators installed, and the user's default one.
 *
 * The default one is the first installed of those listed in the `xdg-terminals.list` files, as in the
 * [Default Terminal Execution proposal](https://gitlab.freedesktop.org/terminal-wg/specifications)
 * (what `xdg-terminal-exec` and GLib use): `$XDG_CONFIG_HOME`, `$XDG_CONFIG_DIRS` and
 * `$XDG_DATA_DIRS/xdg-terminal-exec`, the desktop specific ones (e.g. `cuarzo-xdg-terminals.list`)
 * first in each folder. Everything is read on each call: changes are noticed right away.
 */
class CZ::XDGTerminal
{
public:
    /// The terminals installed (entries of the TerminalEmulator category that aren't hidden), by name.
    static std::vector<std::shared_ptr<const XDGDesktopEntry>> List(XDGKit &kit) noexcept;

    /// The default terminal. If none is configured, a well known one or else the first of List().
    /// nullptr if there are none.
    static std::shared_ptr<const XDGDesktopEntry> Default(XDGKit &kit) noexcept;

    /**
     * @brief Makes the terminal with desktop file id @p id the default one.
     *
     * Saved in the user's `xdg-terminals.list` (or in the one specific to this desktop, if there's
     * one), before the others listed there, which are kept.
     *
     * @return false if it couldn't be saved.
     */
    static bool SetDefault(XDGKit &kit, const std::string &id) noexcept;

    /**
     * @brief The command (an Exec value, see XDGDesktopEntry::launch()) that opens a window of
     *        @p terminal in the folder @p dir.
     *
     * It's started in @p dir, and told about it if it takes an option for it (`X-TerminalArgDir` in
     * its entry, or known ones): a terminal already running opens the window from its own process.
     */
    static std::string ExecIn(const XDGDesktopEntry &terminal, const std::filesystem::path &dir) noexcept;
};

#endif // XDGTERMINAL_H
