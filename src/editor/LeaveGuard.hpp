#pragma once
#include "editor/RmlControls.hpp"
#include <optional>
namespace vsb {
struct LeaveGuard {
    std::optional<rml::Edit> pending;
    bool request(rml::Edit next, bool dirty, bool playing) {
        if (pending || playing)
            return false;
        if (!dirty)
            return true;
        pending = std::move(next);
        return false;
    }
    template <class Save> std::optional<rml::Edit> decide(std::string_view decision, Save save) {
        if (!pending)
            return {};
        if (decision == "btn-unsaved-cancel") {
            pending.reset();
            return {};
        }
        if (decision == "btn-unsaved-save")
            save();
        else if (decision != "btn-unsaved-discard")
            return {};
        auto next = std::move(pending);
        pending.reset();
        return next;
    }
};
} // namespace vsb
