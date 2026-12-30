#include <CZ/XDG/XDGBrowser.h>
#include <CZ/XDG/XDGDesktopEntry.h>
#include <CZ/XDG/XDGKit.h>
#include <CZ/XDG/XDGMimeDatabase.h>
#include <algorithm>
#include <cctype>

using namespace CZ;

static constexpr const char *Http { "x-scheme-handler/http" };
static constexpr const char *Https { "x-scheme-handler/https" };
static constexpr const char *Html { "text/html" };

static std::string Lower(std::string s) noexcept
{
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c){ return std::tolower(c); });
    return s;
}

std::vector<std::shared_ptr<const XDGDesktopEntry>> XDGBrowser::List(XDGKit &kit) noexcept
{
    const auto current { Default(kit) };
    auto browsers { kit.mimeDatabase().apps(Https) };

    std::erase_if(browsers, [&current](const auto &app){
        return app != current && (app->noDisplay || app->exec.empty() || !app->supportsMimeType(Https) || !app->supportsMimeType(Html));
    });

    std::sort(browsers.begin(), browsers.end(), [](const auto &a, const auto &b){
        const std::string nameA { Lower(a->name) }, nameB { Lower(b->name) };
        return nameA != nameB ? nameA < nameB : a->id < b->id;
    });

    return browsers;
}

std::shared_ptr<const XDGDesktopEntry> XDGBrowser::Default(XDGKit &kit) noexcept
{
    kit.mimeDatabase().reload();
    return kit.mimeDatabase().defaultApp(Https);
}

bool XDGBrowser::SetDefault(XDGKit &kit, const std::string &id) noexcept
{
    const auto app { kit.desktopEntry(id) };

    if (!app)
        return false;

    std::vector<std::string> types { Http, Https };

    for (const char *type : { Html, "application/xhtml+xml" })
        if (app->supportsMimeType(type))
            types.emplace_back(type);

    // Other browsers set these too when they become the default one
    for (const char *type : { "x-scheme-handler/about", "x-scheme-handler/unknown" })
        if (kit.mimeDatabase().userDefaultApp(type))
            types.emplace_back(type);

    return kit.mimeDatabase().setDefaultApp(id, types);
}
