#include "editor/AssetIndex.hpp"
#include "TestDirectory.hpp"
using namespace vsb;
int main() {
    test::TestDirectory root("Assets with spaces");
    std::filesystem::create_directories(root.path/"experiments"/"demo A");
    std::filesystem::create_directories(root.path/"experiments_other");
    test::write(root.path/"experiments"/"demo A"/"file.glsl","x");
    test::write(root.path/"other.png","x");
    auto index = scanAssets(root.path);
    test::check(index.inScope({}, "experiments_other") && index.inScope({},{}),"project root");
    test::check(index.inScope("experiments","experiments/demo A"),"experiment subtree");
    for (auto path : {"experiments_other","","../","experiments/../","C:/outside","missing"})
        test::check(!index.inScope("experiments",path),"outside scope");
    test::check(index.filter("experiments","").size()==1,"filtered by scope");
    test::check(index.filter({},"").size()==2,"project wide");
}
