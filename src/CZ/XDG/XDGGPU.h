#ifndef XDGGPU_H
#define XDGGPU_H

#include <CZ/XDG/XDG.h>
#include <string>
#include <utility>
#include <vector>

/**
 * @brief A graphics card apps can render with, and how to launch them on it.
 *
 * On machines with more than one (e.g. a laptop with integrated and dedicated graphics), apps
 * render with the default one unless they're started with the environment that selects another
 * (what GNOME's "Launch using Dedicated Graphics Card" and `switcheroo-control` do):
 *
 * - Mesa drivers: `DRI_PRIME=pci-<domain>_<bus>_<device>_<function>` (OpenGL and Vulkan).
 * - NVIDIA's proprietary driver: `__NV_PRIME_RENDER_OFFLOAD=1`, `__GLX_VENDOR_LIBRARY_NAME=nvidia`
 *   and `__VK_LAYER_NV_optimus=NVIDIA_only`.
 *
 * The cards are read from sysfs (`/sys/class/drm`, those with a render node) and named with the
 * PCI ids database (hwdata), no service needed. See XDGDesktopEntry::launch() to start an app on
 * one, and XDGDesktopEntry::prefersNonDefaultGPU for apps that ask for it.
 */
struct CZ::XDGGPU
{
    std::string name;        ///< E.g. "NVIDIA GeForce RTX 4060" (the vendor alone if unknown)
    std::string vendor;      ///< E.g. "NVIDIA", "Intel", "AMD"
    std::string driver;      ///< The kernel driver, e.g. "i915", "amdgpu", "nvidia", "nouveau"
    std::string pciAddress;  ///< E.g. "0000:01:00.0" (empty if it isn't a PCI device)
    std::string card;        ///< Its DRM node's name, e.g. "card1"
    bool isDefault { false }; ///< The one apps use unless told otherwise (the boot display's)

    /// What an app is started with to render on it (name, value).
    std::vector<std::pair<std::string, std::string>> environment;

    /**
     * @brief The graphics cards, the default one first.
     *
     * Read once (cards aren't expected to come and go); pass @p reload to read them again.
     */
    static const std::vector<XDGGPU> &List(bool reload = false) noexcept;

    /// The default one (nullptr if there's none).
    static const XDGGPU *Default() noexcept;

    /**
     * @brief The one apps asking for a non-default card get (see
     *        XDGDesktopEntry::prefersNonDefaultGPU): the first that isn't the default one, or
     *        nullptr if there's only one.
     */
    static const XDGGPU *NonDefault() noexcept;
};

#endif // XDGGPU_H
