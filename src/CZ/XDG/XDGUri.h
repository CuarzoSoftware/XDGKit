#ifndef XDGURI_H
#define XDGURI_H

#include <CZ/XDG/XDG.h>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

/**
 * @brief The `file://` URIs of files, as programs share them (drag & drop, the clipboard, D-Bus...).
 */
class CZ::XDGUri
{
public:
    /// The URI of an absolute path, percent-encoded: `/home/user/My File` → `file:///home/user/My%20File`.
    static std::string FromPath(const std::filesystem::path &path) noexcept;

    /**
     * @brief The path of a `file://` URI, percent-decoded.
     *
     * Empty if it isn't one, or if it's of another computer (`file://host/path`: only `localhost`, and
     * the name of this one, are local).
     */
    static std::filesystem::path ToPath(std::string_view uri) noexcept;

    /// A `text/uri-list` with @p files.
    static std::string List(const std::vector<std::filesystem::path> &files) noexcept;

    /// The local files of a `text/uri-list`. Comments and other URIs are skipped.
    static std::vector<std::filesystem::path> ParseList(std::string_view list) noexcept;
};

#endif // XDGURI_H
