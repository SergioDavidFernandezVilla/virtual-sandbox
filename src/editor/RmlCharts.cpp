#include "editor/RmlDocument.hpp"
namespace vsb::rml {
void ShellDocument::releaseCharts() {
    if (curve_)
        host_.renderer().releaseGeometry(curve_);
    for (auto& [key, id] : quads_)
        host_.renderer().releaseGeometry(id);
    quads_.clear();
    curve_ = 0;
}

void ShellDocument::chart(Rect area) {
    auto& renderer = host_.renderer();
    area.y += 24;
    area.height -= 30;
    area.x += 7;
    area.width -= 14;
    if (samples_.size() < 2 || area.width < 2 || area.height < 2)
        return;
    if (!curve_ || dirtyChart_ || curveSize_.width != area.width || curveSize_.height != area.height) {
        if (curve_)
            renderer.releaseGeometry(curve_);
        curve_ = 0;
        auto [lo, hi] = std::ranges::minmax(samples_);
        // A log scale keeps late training visible beside the initial drop.
        const auto scale = [](double loss) { return std::log10(std::max(1e-12, loss)); };
        lo = scale(lo);
        hi = scale(hi);
        std::vector<Vertex> points;
        std::vector<int> indices;
        Point previous{};
        for (int i = 0; i < int(samples_.size()); ++i) {
            float x = float(i) * float(area.width) / float(samples_.size() - 1);
            float y = 2 + float(hi == lo ? .5 : (hi - scale(samples_[i])) / (hi - lo)) * float(area.height - 4);
            if (i) {
                // Offset perpendicular to each segment, even on steep loss changes.
                float dx = x - previous.x, dy = y - previous.y;
                float length = std::hypot(dx, dy);
                int k = int(points.size());
                for (auto center : {previous, Point{x, y}})
                    for (float sign : {-1.f, 1.f})
                        points.push_back({{center.x - sign * dy / length, center.y + sign * dx / length},
                                          {159, 205, 184, 255},
                                          {}});
                indices.insert(indices.end(), {k, k + 1, k + 2, k + 2, k + 1, k + 3});
            }
            previous = {x, y};
        }
        curve_ = renderer.compile(points, indices);
        dirtyChart_ = false;
        curveSize_ = {area.width, area.height};
    }
    if (curve_)
        renderer.draw(curve_, 0, {float(area.x), float(area.y)}, &area);
}
void ShellDocument::thumbnails() {
    auto clip = bounds(*element("asset-rows"));
    auto& renderer = host_.renderer();
    for (auto& id : previews_) {
        const auto& link = links_.at(id);
        auto* tile = get(id);
        auto* slot = tile->GetFirstChild();
        auto r = bounds(*slot);
        if (r.y + r.height <= clip.y || r.y >= clip.y + clip.height || r.x >= clip.x + clip.width)
            continue;
        float aspect = 1;
        auto texture = host_.thumbnail(link.id, aspect);
        tile->SetClass("ready", texture != 0);
        if (!texture)
            continue;
        int h = std::max(1, std::min(r.height, int(float(r.width) * .54f / aspect)));
        int w = std::max(1, int(float(h) * aspect));
        if (quads_.size() >= 128) {
            for (auto& item : quads_)
                renderer.releaseGeometry(item.second);
            quads_.clear();
        }
        auto& quad = quads_[{w, h}];
        if (!quad) {
            Vertex vertices[] = {{{0, 0}, {255, 255, 255, 255}, {0, 0}},
                                 {{float(w), 0}, {255, 255, 255, 255}, {1, 0}},
                                 {{0, float(h)}, {255, 255, 255, 255}, {0, 1}},
                                 {{float(w), float(h)}, {255, 255, 255, 255}, {1, 1}}};
            constexpr int indices[] = {0, 1, 2, 2, 1, 3};
            quad = renderer.compile(vertices, indices);
        }
        renderer.draw(quad, texture, {float(r.x + 3), float(r.y + (r.height - h) / 2)}, &clip);
    }
}
void ShellDocument::render() {
    context_->Render();
    if (data_.hub || data_.unsaved || !form_.empty())
        return;
    if (tab_ == "assets")
        thumbnails();
    if (tab_ == "profiler" && data_.neural)
        chart(bounds(*element("loss-sparkline")));
}
} // namespace vsb::rml
