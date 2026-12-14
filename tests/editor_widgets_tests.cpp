#include "editor/RmlControls.hpp"
#include "TestDirectory.hpp"

int main() {
    using namespace vsb::rml;
    vsb::test::check(ViewportPreferences{}.overlays, "Edit starts with viewport guides");
    vsb::test::check(matches("Polished Copper", "copp"), "case-insensitive filter");
    vsb::test::check(!matches("Copper", "Ceramic"), "exclude unrelated assets");
    auto color = rgb(hsv({1., .5, 0., 1.}));
    vsb::test::check(std::abs(color[1] - .5) < 1e-6, "color picker round trip");
}
