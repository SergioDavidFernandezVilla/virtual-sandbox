#pragma once
#include <cstdint>
#include <filesystem>
#include <memory>

namespace vsb {
struct AssetListing;
struct Thumbnail {
    std::uint64_t texture{};
    float aspect = 1;
};
struct ThumbnailSource {
    virtual Thumbnail request(const std::filesystem::path& root, const std::filesystem::path& file,
                              const std::shared_ptr<const AssetListing>& version) = 0;
protected:
    ~ThumbnailSource() = default;
};

// A slot is released only after its submission fence signals.
struct ThumbnailUse {
    unsigned slots{};
    std::uint64_t last{};
    void touch(unsigned bit, std::uint64_t tick) { slots |= bit; last = tick; }
    void complete(unsigned bit) { slots &= ~bit; }
    bool available() const { return !slots; }
    bool olderThan(const ThumbnailUse* other) const {
        return available() && (!other || last < other->last);
    }
};
}
