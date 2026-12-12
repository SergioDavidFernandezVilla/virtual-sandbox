#include "editor/TargetSelection.hpp"
#include "TestDirectory.hpp"
using namespace vsb;
using namespace vsb::rg;
using test::check;
int main() {
    Graph g;
    g.resources["final"] = {Kind::image};
    g.resources["field"] = {Kind::image,Lifetime::persistent,true,true};
    g.resources["hdr"] = g.resources["ldr"] = {Kind::image};
    g.passes = {{"mrt","graphics",{{"hdr",Use::color_write},{"ldr",Use::color_write}}},
                {"compute","compute",{{"field",Use::storage_write,compute,false,true},{"final",Use::storage_write,compute}}}};
    g.compile();
    TargetSelection target;
    target.refresh(g);
    check(target.choices == std::vector<std::string>{"final","hdr","ldr","field"}, "targets");
    target.name = "field";
    target.refresh(g);
    check(target.name=="field","retain");
    Planner planner;
    const auto writes = g.passes[1].uses;
    planner.before(g,writes);
    planner.finish(writes);
    const UseOf sample{"field",Use::sampled_read,fragment};
    const auto read = planner.before(g,{&sample,1});
    check(read.size()==1 && read[0]==Barrier{"field",1,Kind::image,Layout::general,Layout::sampled,
          {compute,storage_write},{fragment,sampled_read}}, "physical side");
    const UseOf write{"field",Use::storage_write,compute};
    auto next = planner.before(g,{&write,1});
    check(next.size()==1 && next[0].oldLayout==Layout::sampled && (next[0].source.stages & fragment),"next writer");
    target.refresh({});
    check(target.name=="final" && target.choices.size()==1,"fallback");
}
