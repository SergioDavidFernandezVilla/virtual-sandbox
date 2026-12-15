#pragma once
#include "core/PathText.hpp"
#include "core/ProcessMetrics.hpp"
#include "editor/RmlUiBridge.hpp"
#include "rhi/GpuProfiler.hpp"
#include <fstream>

namespace vsb {
// Opt-in, bounded capture. Only used for standalone experiments with an existing completion fence.
struct FrameBenchmark {
    using Clock = std::chrono::steady_clock;
    struct Sample {
        rml::UiTimings ui;
        double forward{}, shadow{}, overlay{};
        bool selected{};
        double cpu{}, draw{}, gpu{}, graph{}, slot{}, acquire{}, submit{}, present{}, wait{}, record{};
        VkExtent2D window{}, image{};
        int mode = -1;
        bool play{}, executed{};
        std::uint64_t step{}, vram{}, rss{};
    };
    GpuProfiler span, overlay;
    Sample current;
    std::vector<Sample> samples;
    Clock::time_point previous = Clock::now();

    explicit FrameBenchmark(const VulkanContext& gpu) : span(gpu, {"submission"}), overlay(gpu, {"overlay"}) {
        samples.reserve(8192);
    }

    void finish(const VulkanContext& gpu) {
        if (samples.size() == samples.capacity())
            throw std::runtime_error("Frame benchmark capacity exceeded");
        if (samples.size() % 30 == 0) {
            const auto memory = gpu.memoryBudget();
            current.vram = memory.available ? memory.used : 0;
            current.rss = sampleProcess().rssBytes.value_or(0);
        }
        const auto now = Clock::now();
        current.cpu = std::chrono::duration<double, std::milli>(now - previous).count();
        previous = now;
        samples.push_back(current);
        current = {};
    }

    void save(const char* path) const {
        std::ofstream out(pathFromText(path));
        out.exceptions(std::ios::failbit | std::ios::badbit);
        out << "cpu,draw,gpu,graph,slot,acquire,submit,present,wait,record,panels,refresh,layout,update,"
               "second,geometry,updates,reasons,width,height,w,h,mode,play,executed,step,vram,rss,neural_forward,neural_shadow,overlay,selected\n";
        for (const auto& s : samples) {
            const auto& ui = s.ui;
            out << s.cpu << ',' << s.draw << ',' << s.gpu << ',' << s.graph << ',' << s.slot << ','
                << s.acquire << ',' << s.submit << ',' << s.present << ',' << s.wait << ',' << s.record << ','
                << ui.panels << ',' << ui.refresh << ',' << ui.layout << ',' << ui.update << ',' << ui.second
                << ',' << ui.geometry << ',' << ui.updates << ',' << ui.fitReasons << ',' << s.window.width
                << ',' << s.window.height << ',' << s.image.width << ',' << s.image.height << ',' << s.mode
                << ',' << s.play << ',' << s.executed << ',' << s.step << ',' << s.vram << ',' << s.rss << ',' << s.forward << ',' << s.shadow << ',' << s.overlay << ',' << s.selected << '\n';
        }
        out.close();
    }
};
}
