#pragma once

#include "editor/RmlInterfaces.hpp"
#include "editor/RmlLayout.hpp"
#include <array>
#include <filesystem>
#include <vector>
#include <map>
#include <set>
#include <deque>
#include <unordered_map>

namespace vsb::rml {
std::string safe(std::string_view);
std::string escape(const std::string&);
void text(Rml::Element&, std::string_view);
void enabled(Rml::Element&, bool);
Rect bounds(Rml::Element&);
class ShellDocument final : public Document, public Rml::EventListener {
public:
    ShellDocument(SystemHost& host, const char* root);
    ~ShellDocument();
    void destroy() noexcept override { delete this; }
    void dimensions(Size pixels, Point density, float scale) override;
    void process(const SDL_Event& event, unsigned modifiers) override;
    void suspend() override;
    void update(const Model& model) override;
    void render() override;
    std::span<const std::string> ids() const override { return ids_; }
    DomElement inspect(const char* id) const override;
    bool resizing() const override { return split_ != Split::none; }
    unsigned revision() const override { return revision_; }
    void ProcessEvent(Rml::Event& event) override;

private:
    enum class Split { none, left, right, bottom };
    bool reload();
    // Only permanent document nodes live in this cache. Row markup can change at any time.
    std::unordered_map<std::string_view, Rml::Element*> mounted_;
    Rml::Element* element(const char* id) const {
        auto it = mounted_.find(id);
        return it == mounted_.end() ? document_->GetElementById(id) : it->second;
    }
    void applyLayout();
    void fit(Size image);
    void move(Point position, int modifiers);
    bool pointerOnViewport() const;
    void click(Rml::Element& element);
    void shutdown() noexcept;

    void refresh(const Model&);
    void inspector();
    void lists();
    void telemetry();
    void panelClick(std::string id);
    bool press(const Rml::Element*);
    bool scrub(float, int);
    bool release();
    bool key(SDL_Keycode, int, bool);
    void cancel();
    void send(Op op, std::string id = {}, Values v = {});
    void preview();
    void releaseCharts();
    void chart(Rect);
    void thumbnails();
    void markup(const char*, std::string&, const std::string&);
    Rml::Element* get(const std::string& id) const { return element(id.c_str()); }
    void forms(const Model&);
    void formClick(const std::string&);
    bool formKey(SDL_Keycode, int);
    void submit(std::string, std::string = {}, std::string = {});
    std::string form_, optionsHtml_, catalogHtml_, componentsHtml_, meshHtml_, templatesHtml_;
    std::map<std::string, Asset> formLinks_;
    size_t templateIndex_ = 4;
    Panels data_;
    std::string tab_ = "assets", schema_, treeMarkup_, pathMarkup_, assetsMarkup_, bars_, active_, input_;
    std::map<std::string, Edit> links_;
    std::map<std::string, std::string> groups_;
    std::vector<std::string> ids_, listIds_, previews_;
    bool listsDirty_ = true;
    double nextMeterUpdate_ = 0;
    std::string treeFilter_, assetFilter_, logFilter_;
    std::array<bool, 3> previousLevels_{};
    std::set<std::string> folded_{"Camera"}, expanded_, hsv_, collapsed_;
    std::map<std::string, double> hues_, gains_;
    std::array<bool, 3> levels_{true, true, true};
    std::deque<uint64_t> logIds_;
    std::deque<Message> logs_;
    uint64_t clear_{}, lastStep_{};
    bool list_{}, typing_{}, replace_{}, dirtyChart_ = true;
    std::deque<double> samples_;
    Handle curve_{};
    Size curveSize_{};
    std::map<std::pair<int, int>, Handle> quads_;
    struct Control {
        Field field;
        int axis;
        Values displayed;
        double gain;
    };
    std::map<std::string, Control> controls_;
    Control control_{};
    DragFloat drag_;
    SystemHost& host_;
    std::filesystem::path root_;
    RmlDrawInterface render_;
    RmlSdlSystemInterface system_;
    NativeFiles files_;
    Rml::Context* context_ = nullptr;
    Rml::ElementDocument* document_ = nullptr;
    Size size_{1280, 720};
    Point density_{1, 1}, pointer_, splitPress_;
    float scale_ = 1, splitStart_ = 0;
    Splits splits_;
    Rect image_;
    Size imageSize_;
    Split split_ = Split::none;
    void viewportEvent(Pointer, Point delta = {}, float wheel = 0);
    int cameraButton_ = -1;
    std::vector<std::string> targets_;
    unsigned revision_ = 0;
    bool reloadRequested_ = false, layoutDirty_ = true;
};
} // namespace vsb::rml
