#include <pty/error.h>

#include <array>
#include <cstddef>
#include <string>
#include <string_view>

namespace lcf::pty {

namespace {

constexpr std::array<std::string_view, 11> k_error_messages {{
    "success",
    "invalid argument",
    "pseudo terminal session is already running",
    "pseudo terminal session is not running",
    "failed to spawn pseudo terminal child process",
    "failed to read from pseudo terminal",
    "failed to write to pseudo terminal",
    "failed to resize pseudo terminal",
    "failed to send signal to pseudo terminal child process",
    "pseudo terminal memory allocation failed",
    "pseudo terminal operation is unsupported on this platform",
}};

class PtyErrorCategory final : public std::error_category
{
public:
    const char * name() const noexcept override { return "lcf.pty"; }

    std::string message(int value) const override
    {
        if (value >= 0 and static_cast<std::size_t>(value) < k_error_messages.size()) {
            return std::string {k_error_messages[static_cast<std::size_t>(value)]};
        }
        return "unknown pseudo terminal error";
    }
};

} // namespace

const std::error_category & error_category() noexcept
{
    static const PtyErrorCategory k_category {};
    return k_category;
}

} // namespace lcf::pty
