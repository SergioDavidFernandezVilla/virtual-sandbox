#pragma once
#include "control/ControlTypes.hpp"
#include <nlohmann/json_fwd.hpp>

namespace vsb::mcp_wire {
nlohmann::json sceneTool();
SceneCommand decodeSceneCommand(const nlohmann::json& arguments);
nlohmann::json sceneJson(const EcsState& scene);
}
