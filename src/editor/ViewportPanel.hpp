#pragma once
#include "editor/EditorActions.hpp"
#include <chrono>

namespace vsb {
class Experiment;

class ViewportPanel {
public:
    void draw(Experiment* experiment, std::uint64_t texture, float delta, bool& visible,
              ViewportState& state, std::optional<EditorAction>& action);

private:
    std::array<std::uint32_t, 2> candidate_{};
    std::chrono::steady_clock::time_point changed_{};
    bool sizeSent_ = false;
    bool dragging_[3]{};
};
}
