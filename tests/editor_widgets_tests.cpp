#include "editor/EditorWidgets.hpp"
#include "TestDirectory.hpp"
using namespace vsb;
int main() {
    float axes[]{-12.f,4.f,.5f};
    test::check(widgets::resetAxis(axes[1],false) && axes[1]==0.f,"reset position");
    test::check(!widgets::resetAxis(axes[1],false) && axes[0]==-12.f && axes[2]==.5f,"isolated no-op");
    test::check(widgets::resetAxis(axes[2],true) && axes[2]==1.f,"reset scale");
    test::check(std::string_view(widgets::numberFormat(2))=="%.3g","compact format");
    test::check(std::string_view(widgets::numberFormat(4))=="%.3f","normal format");
}
