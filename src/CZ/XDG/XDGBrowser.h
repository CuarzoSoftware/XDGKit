#ifndef XDGBROWSER_H
#define XDGBROWSER_H

#include <CZ/XDG/XDG.h>
#include <memory>
#include <string>
#include <vector>

/**
 * @brief The web browsers installed, and the user's default one.
 *
 * The default one is the default app for links (`x-scheme-handler/https`) in the `mimeapps.list`
 * files, see XDGMimeDatabase: what `xdg-open`, GLib and the OpenURI portal use. The files are read
 * on each call: changes are noticed right away.
 */
class CZ::XDGBrowser
{
public:
    /// The browsers installed (apps that open https links and web pages), by name. The hidden ones
    /// (NoDisplay) aren't listed, unless it's the default one.
    static std::vector<std::shared_ptr<const XDGDesktopEntry>> List(XDGKit &kit) noexcept;

    /// The default browser, nullptr if there are none. If it was never chosen, any that opens links.
    static std::shared_ptr<const XDGDesktopEntry> Default(XDGKit &kit) noexcept;

    /**
     * @brief Makes the browser with desktop file id @p id the default one: for links, and for the web
     *        pages (files) it can open.
     *
     * @return false if it couldn't be saved.
     */
    static bool SetDefault(XDGKit &kit, const std::string &id) noexcept;
};

#endif // XDGBROWSER_H
