#include "core/Telemetry.hpp"
#include "core/GpuTimings.hpp"
#include "control/ControlQueue.hpp"
#include "TestDirectory.hpp"
using namespace vsb;
using test::check;
int main() {
    TimingHistory history;
    check(!history.snapshot({"a"}).samples && passFraction(1,0)==0,"empty");
    for (int i=0;i<=30;++i)
        history.push({double(i),{i*.25,i*.75},{true,true}});
    auto s = history.snapshot({"a","b"});
    check(s.samples==30 && s.average.total==15.5 && s.last.total==30,"rolling");
    check(passFraction(s.average.passes[1].ms,s.average.total)==.75,"fraction");
    test::TestDirectory tmp("profiler logs");
    Telemetry file(tmp.path);
    ControlQueue queue;
    for (auto* telemetry : {&file,queue.telemetry()}) {
        telemetry->mcpCall({},"get_state",5,1,1,true);
        telemetry->mcpCall({},"get_state",4,0,2,false);
        const auto totals = telemetry->totals();
        check(totals.calls==2 && totals.input==3 && totals.output==1,"MCP totals");
    }
    check(file.summary()["mcp"]["calls"]==2,"JSONL counters");
}
