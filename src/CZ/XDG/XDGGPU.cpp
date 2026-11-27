#include <CZ/XDG/XDGGPU.h>
#include <CZ/XDG/XDGLog.h>
#include <algorithm>
#include <filesystem>
#include <fstream>

using namespace CZ;
namespace fs = std::filesystem;

static std::string ReadLine(const fs::path &file) noexcept
{
    std::ifstream in { file };
    std::string line;
    std::getline(in, line);

    while (!line.empty() && (line.back() == '\n' || line.back() == '\r' || line.back() == ' '))
        line.pop_back();

    return line;
}

// "0x10de" → "10de"
static std::string HexId(std::string id) noexcept
{
    if (id.starts_with("0x") || id.starts_with("0X"))
        id.erase(0, 2);

    std::transform(id.begin(), id.end(), id.begin(), [](unsigned char c){ return char(std::tolower(c)); });
    return id;
}

static std::string VendorName(const std::string &vendorId) noexcept
{
    if (vendorId == "10de") return "NVIDIA";
    if (vendorId == "8086") return "Intel";
    if (vendorId == "1002" || vendorId == "1022") return "AMD";
    return {};
}

/*
 * The device's name in the PCI ids database (hwdata):
 *
 * 10de  NVIDIA Corporation
 * \t28b8  AD107GLM [RTX 2000 Ada Generation Laptop GPU]
 *
 * The marketing name is the one in brackets, if any.
 */
static std::string DeviceName(const std::string &vendorId, const std::string &deviceId) noexcept
{
    for (const char *path : { "/usr/share/hwdata/pci.ids", "/usr/share/misc/pci.ids", "/usr/share/pci.ids" })
    {
        std::ifstream in { path };
        std::string line;
        bool inVendor { false };

        while (std::getline(in, line))
        {
            if (line.empty() || line.front() == '#')
                continue;

            if (line.front() != '\t')
            {
                // Past the vendor's devices
                if (inVendor)
                    break;

                inVendor = line.starts_with(vendorId + "  ");
                continue;
            }

            if (!inVendor || line.size() < 8 || line[1] == '\t' || line.compare(1, deviceId.size(), deviceId) != 0)
                continue;

            std::string name { line.substr(1 + deviceId.size()) };
            name.erase(0, name.find_first_not_of(' '));

            const size_t open { name.rfind('[') }, close { name.rfind(']') };

            if (open != std::string::npos && close != std::string::npos && close > open + 1)
                name = name.substr(open + 1, close - open - 1);

            return name;
        }
    }

    return {};
}

static std::vector<XDGGPU> Scan() noexcept
{
    std::vector<XDGGPU> gpus;
    std::error_code ec;

    for (const auto &entry : fs::directory_iterator("/sys/class/drm", ec))
    {
        // card0, card1... (not their connectors: card0-HDMI-A-1)
        const std::string card { entry.path().filename().string() };

        if (!card.starts_with("card") || card.find('-') != std::string::npos)
            continue;

        const fs::path device { entry.path() / "device" };

        // Display-only devices can't render
        bool renders { false };

        for (const auto &node : fs::directory_iterator(device / "drm", ec))
            renders |= node.path().filename().string().starts_with("renderD");

        if (!renders)
            continue;

        XDGGPU gpu;
        gpu.card = card;
        gpu.isDefault = ReadLine(device / "boot_vga") == "1";
        gpu.driver = fs::read_symlink(device / "driver", ec).filename().string();

        const std::string vendorId { HexId(ReadLine(device / "vendor")) };
        const std::string deviceId { HexId(ReadLine(device / "device")) };
        gpu.vendor = VendorName(vendorId);

        // PCI devices are /sys/devices/.../0000:01:00.0
        if (const std::string address { fs::canonical(device, ec).filename().string() };
            std::count(address.begin(), address.end(), ':') == 2 && address.find('.') != std::string::npos)
            gpu.pciAddress = address;

        const std::string model { vendorId.empty() ? std::string {} : DeviceName(vendorId, deviceId) };

        // The model usually doesn't name its vendor ("GeForce RTX 4060", "Raptor Lake-P [Iris Xe Graphics]")
        if (model.empty())
            gpu.name = gpu.vendor.empty() ? "Graphics Card (" + card + ")" : gpu.vendor + " Graphics";
        else if (gpu.vendor.empty() || model.find(gpu.vendor) != std::string::npos)
            gpu.name = model;
        else
            gpu.name = gpu.vendor + " " + model;

        // See the class description
        if (gpu.driver == "nvidia")
            gpu.environment = {
                { "__NV_PRIME_RENDER_OFFLOAD", "1" },
                { "__GLX_VENDOR_LIBRARY_NAME", "nvidia" },
                { "__VK_LAYER_NV_optimus", "NVIDIA_only" } };
        else if (!gpu.pciAddress.empty())
        {
            std::string tag { "pci-" + gpu.pciAddress };
            std::replace(tag.begin(), tag.end(), ':', '_');
            std::replace(tag.begin(), tag.end(), '.', '_');
            gpu.environment = { { "DRI_PRIME", tag } };
        }

        gpus.emplace_back(std::move(gpu));
    }

    // In a stable order (card0, card1...), the default one first. None is the boot display's
    // (e.g. no firmware display): the first one
    std::sort(gpus.begin(), gpus.end(), [](const XDGGPU &a, const XDGGPU &b){ return a.card < b.card; });

    if (!gpus.empty() && std::none_of(gpus.begin(), gpus.end(), [](const XDGGPU &g){ return g.isDefault; }))
        gpus.front().isDefault = true;

    std::stable_sort(gpus.begin(), gpus.end(), [](const XDGGPU &a, const XDGGPU &b){ return a.isDefault && !b.isDefault; });

    for (const XDGGPU &gpu : gpus)
        XDGLog(CZDebug, CZLN, "Graphics card {}: {} ({}{})", gpu.card, gpu.name, gpu.driver, gpu.isDefault ? ", default" : "");

    return gpus;
}

const std::vector<XDGGPU> &XDGGPU::List(bool reload) noexcept
{
    static std::vector<XDGGPU> gpus { Scan() };

    if (reload)
        gpus = Scan();

    return gpus;
}

const XDGGPU *XDGGPU::Default() noexcept
{
    const auto &gpus { List() };
    return gpus.empty() ? nullptr : &gpus.front();
}

const XDGGPU *XDGGPU::NonDefault() noexcept
{
    const auto &gpus { List() };
    return gpus.size() < 2 ? nullptr : &gpus[1];
}
