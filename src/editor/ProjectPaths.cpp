#include "editor/ProjectPaths.hpp"
#include "core/PathText.hpp"
#include <SDL3/SDL_filesystem.h>
#include <SDL3/SDL_error.h>
#include <SDL3/SDL_stdinc.h>
#include <memory>
#include <stdexcept>

namespace vsb {
std::filesystem::path editorConfigDir(const std::filesystem::path& overrideDir) {
    if (!overrideDir.empty())
        return std::filesystem::absolute(overrideDir);
    const std::unique_ptr<char, decltype(&SDL_free)> path(SDL_GetPrefPath("virtualSandbox", "editor"), SDL_free);
    if (!path)
        throw std::runtime_error(SDL_GetError());
    return pathFromText(path.get());
}
}
