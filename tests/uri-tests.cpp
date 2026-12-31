// The URIs of files and the folders of the user

#include <CZ/XDG/XDGUri.h>
#include <CZ/XDG/XDGUserDirs.h>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <unistd.h>

using namespace CZ;
namespace fs = std::filesystem;

static int Failed {};

static void Check(bool ok, const char *what)
{
    if (ok)
        return;

    Failed++;
    std::printf("FAILED: %s\n", what);
}

static void Uris()
{
    Check(XDGUri::FromPath("/home/user/My File") == "file:///home/user/My%20File", "encodes spaces");
    Check(XDGUri::ToPath("file:///home/user/My%20File") == "/home/user/My File", "decodes spaces");
    Check(XDGUri::ToPath("file://localhost/tmp/a") == "/tmp/a", "localhost is local");
    Check(XDGUri::ToPath("file://another.example/tmp/a").empty(), "other computers aren't local");
    Check(XDGUri::ToPath("https://example.com/a").empty(), "only file URIs");
    Check(XDGUri::ToPath("").empty(), "empty URI");

    for (const char *path : { "/a/100%", "/a/#1?.txt", "/a/ñandú/日本", "/a/new\nline", "/a/%20" })
        Check(XDGUri::ToPath(XDGUri::FromPath(path)) == path, path);

    const std::vector<fs::path> files { "/a/one", "/b/two words", "/c/ñ" };
    Check(XDGUri::ParseList(XDGUri::List(files)) == files, "a list comes back the same");
    Check(XDGUri::ParseList("# comment\r\nfile:///a\r\nhttps://b\r\n\r\nfile:///c\n") ==
          std::vector<fs::path> { "/a", "/c" }, "skips comments and other URIs");
    Check(XDGUri::ParseList("").empty(), "empty list");
}

static void UserDirs(const fs::path &home)
{
    setenv("HOME", home.c_str(), 1);
    setenv("XDG_CONFIG_HOME", (home / ".config").c_str(), 1);

    Check(XDGUserDirs::Get(XDGUserDirs::Downloads) == home / "Downloads", "English name without a file");

    fs::create_directories(home / ".config");
    std::ofstream(home / ".config/user-dirs.dirs")
        << "# comment\n"
           "XDG_DESKTOP_DIR=\"$HOME/Escritorio\"\n"
           "XDG_MUSIC_DIR=\"/data/Música\"\n"
           "XDG_VIDEOS_DIR=\"$HOME/\"\n";

    Check(XDGUserDirs::Get(XDGUserDirs::Desktop) == home / "Escritorio", "relative to the home folder");
    Check(XDGUserDirs::Get(XDGUserDirs::Music) == "/data/Música", "absolute");
    Check(XDGUserDirs::Get(XDGUserDirs::Videos) == home / "Videos", "removed ones");
    Check(XDGUserDirs::Get(XDGUserDirs::Pictures) == home / "Pictures", "missing ones");
}

int main()
{
    char dir[] { "/tmp/cz-xdgkit-tests-XXXXXX" };

    if (!mkdtemp(dir))
        return 1;

    Uris();
    UserDirs(dir);

    std::error_code error;
    fs::remove_all(dir, error);

    if (Failed == 0)
        std::puts("All right");

    return Failed != 0;
}
