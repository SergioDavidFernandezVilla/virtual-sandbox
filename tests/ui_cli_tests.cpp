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
    if (parse("").headless || parse("--ui=rmlui").headless || !parse("--ui=rmlui", true).headless)
        return 1;
    for (const auto flag : {"--ui=", "--ui=other", "--ui", "--ui=imgui"}) {
        try {
            parse(flag);
            return 2;
        } catch (const std::runtime_error& error) {
            if (std::string(error.what()).find("Omit --ui to use RmlUi") == std::string::npos)
                return 3;
        }
    }
}
