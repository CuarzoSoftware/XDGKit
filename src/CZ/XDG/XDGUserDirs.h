#ifndef XDGUSERDIRS_H
#define XDGUSERDIRS_H

#include <CZ/XDG/XDG.h>
#include <filesystem>

/**
 * @brief The folders of the user for each kind of file (Desktop, Documents...), wherever they are and
 *        whatever they're called in their language.
 *
 * As xdg-user-dirs sets them in `user-dirs.dirs` (in CZPaths::Config()), read each time.
 */
class CZ::XDGUserDirs
{
public:
    enum Folder
    {
        Desktop,
        Documents,
        Downloads,
        Music,
        Pictures,
        PublicShare,
        Templates,
        Videos
    };

    /**
     * @brief Where @p folder is. It may not exist.
     *
     * If it isn't set, or it's the home folder (what xdg-user-dirs does with the ones that were
     * removed), the one with its English name in the home folder, e.g. `~/Downloads`. Empty without a home.
     */
    static std::filesystem::path Get(Folder folder) noexcept;
};

#endif // XDGUSERDIRS_H
