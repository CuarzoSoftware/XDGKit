#include <CZ/XDG/XDGUri.h>
#include <CZ/Core/Utils/CZStringUtils.h>
#include <climits>
#include <unistd.h>

using namespace CZ;
namespace fs = std::filesystem;

static int HexValue(char c) noexcept
{
    return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
}

std::string XDGUri::FromPath(const fs::path &path) noexcept
{
    static constexpr char hex[] { "0123456789ABCDEF" };
    std::string uri { "file://" };

    for (const char ch : path.string())
    {
        const auto c { static_cast<unsigned char>(ch) };

        if ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '/' || c == '-' || c == '.' || c == '_' || c == '~')
            uri += ch;
        else
        {
            uri += '%';
            uri += hex[c >> 4];
            uri += hex[c & 15];
        }
    }

    return uri;
}

fs::path XDGUri::ToPath(std::string_view uri) noexcept
{
    if (uri.size() < 7 || CZStringUtils::Lower(uri.substr(0, 7)) != "file://")
        return {};

    uri.remove_prefix(7);
    const auto slash { uri.find('/') };

    if (slash == std::string_view::npos)
        return {};

    if (const std::string host { CZStringUtils::Lower(uri.substr(0, slash)) }; !host.empty() && host != "localhost")
    {
        char name[HOST_NAME_MAX + 1] {};

        if (gethostname(name, sizeof(name) - 1) != 0 || host != CZStringUtils::Lower(name))
            return {};
    }

    uri.remove_prefix(slash);
    std::string path;

    for (size_t i = 0; i < uri.size(); i++)
    {
        const int high { uri[i] == '%' && i + 2 < uri.size() ? HexValue(uri[i + 1]) : -1 };
        const int low { high >= 0 ? HexValue(uri[i + 2]) : -1 };

        if (low < 0)
        {
            path += uri[i];
            continue;
        }

        // No file has it, and it'd cut the path
        if (high == 0 && low == 0)
            return {};

        path += char(high << 4 | low);
        i += 2;
    }

    return path;
}

std::string XDGUri::List(const std::vector<fs::path> &files) noexcept
{
    std::string list;

    for (const auto &file : files)
        list += FromPath(file) + "\r\n";

    return list;
}

std::vector<fs::path> XDGUri::ParseList(std::string_view list) noexcept
{
    std::vector<fs::path> files;

    for (const std::string &line : CZStringUtils::Split(list, '\n'))
        if (fs::path path { ToPath(CZStringUtils::Trim(line, std::string_view(" \t\r\0", 4))) }; !path.empty())
            files.emplace_back(std::move(path));

    return files;
}
