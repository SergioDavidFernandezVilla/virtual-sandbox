#include "editor/AssetIndex.hpp"
#include "editor/AssetOps.hpp"
#include "TestDirectory.hpp"
using namespace vsb;
using test::check;
int main() {
    namespace fs = std::filesystem;
    test::TestDirectory tmp("project with spaces");
    auto root = tmp.path / "Project";
    fs::create_directories(root / "Art Files");
    test::write(root / "Art Files" / "Hero.PNG","x");
    test::write(root / "other.txt","x");
    test::write(root / "scene.vsb.toml","[scene]");
    test::write(root / "project.vsb.toml","[project]");
    auto index = scanAssets(root);
    check(index.files.size() == 2 && index.filter({}, ".png").size()==1, "extensions");
    check(index.filter("Art Files","hero").size()==1 && index.experiments.size()==1, "filter");
    for (auto p : {"../x","Art Files/../../x","/outside","C:/outside","//server/share","foo:bar"})
        check(!AssetOps::resolve(root,p), "reject escape");
    check(!AssetOps::resolve(root,tmp.path), "absolute");
#ifdef _WIN32
    check(fs::exists(checkedAsset(root,"art files/hero.png")), "case insensitive");
#endif
    test::write(root / "bad.gltf", R"({"buffers":[{"uri":"../escape.bin"}]})");
    test::write(tmp.path / "escape.bin","bad");
    bool rejected = false;
    try { checkedAsset(root,"bad.gltf"); } catch (const std::exception&) { rejected = true; }
    check(rejected, "reject gltf escape");
    std::error_code ec;
    fs::create_directory_symlink(tmp.path,root/"link",ec);
    if (!ec) check(!AssetOps::resolve(root,"link/escape.bin"),"symlink");
    test::write(root / "escape.vsb.toml","[scene]\npipeline = '../outside.toml'");
    rejected = false;
    try { checkedAsset(root,"escape.vsb.toml"); } catch (const std::exception&) { rejected = true; }
    check(rejected, "scene dependencies");
    AssetIndex worker;
    worker.request(tmp.path);
    worker.request(root);
    const auto wait = [&](std::string file, bool present) {
        for (int i=0;i<60;++i) {
            if (auto snapshot = worker.take(); snapshot && snapshot->folders.contains("Art Files") &&
                !snapshot->folders.contains("Project") && (!snapshot->filter({},file).empty()) == present) return;
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
        throw std::runtime_error("watch timeout");
    };
    wait("Hero",true);
    test::write(root/"new.slang","x");
    wait("new.slang",true);
    fs::rename(root/"new.slang",root/"other.glsl");
    wait("other.glsl",true);
    fs::remove(root/"other.glsl");
    wait("other.glsl",false);
}
