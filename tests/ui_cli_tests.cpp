#include "core/CliOptions.hpp"
#include <array>
#include <stdexcept>
#include <string>

namespace {
vsb::CliOptions parse(std::string flag, bool headless = false) {
    std::string executable = "virtualSandbox";
    std::string noWindow = "--headless";
    std::array args{executable.data(), flag.data(), noWindow.data()};
    vsb::CliOptions options;
    vsb::parseCli(flag.empty() ? 1 : headless ? 3 : 2, args.data(), options);
    return options;
}
}

int main() {
    using vsb::UiBackend;
    if (parse("").ui != UiBackend::imgui || parse("--ui=imgui").ui != UiBackend::imgui ||
        parse("--ui=rmlui").ui != UiBackend::rmlui || !parse("--ui=rmlui", true).headless)
        return 1;
    for (const auto flag : {"--ui=", "--ui=other", "--ui"}) {
        try {
            parse(flag);
            return 2;
        } catch (const std::runtime_error& error) {
            const std::string message = error.what();
            if (message.find("--ui=imgui") == std::string::npos || message.find("--ui=rmlui") == std::string::npos)
                return 3;
        }
    }
}
