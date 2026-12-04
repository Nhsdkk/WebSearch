#ifndef WEBSEARCH_SEARCH_SKIPPING_INCLUDE_SKIP_TABLE_HPP_
#define WEBSEARCH_SEARCH_SKIPPING_INCLUDE_SKIP_TABLE_HPP_

#include <cstddef>
#include <cstdint>
#include <iosfwd>
#include <vector>

namespace skipping {

struct Counters {
    std::uint64_t document_comparisons = 0;
    std::uint64_t checkpoint_comparisons = 0;
    std::uint64_t jumps = 0;
    std::uint64_t skipped_postings = 0;
    std::uint64_t position_comparisons = 0;
};

struct SkipPoint {
    static constexpr std::uint64_t kSize = 8;
    std::uint32_t document = 0;
    std::uint32_t posting = 0;

    void Validate(std::uint32_t expected_document, std::size_t expected_posting) const;
    bool operator==(const SkipPoint&) const = default;
    friend std::istream& operator>>(std::istream& input, SkipPoint& point);
    friend std::ostream& operator<<(std::ostream& output, const SkipPoint& point);
};

class SkipTable {
   public:
    static constexpr std::uint32_t kDefaultStride = 24;

    SkipTable() = default;
    SkipTable(const std::vector<std::uint32_t>& documents, const std::vector<std::uint32_t>& frequencies,
              std::uint32_t stride);
    SkipTable(const std::vector<std::uint32_t>& documents, const std::vector<std::uint32_t>& frequencies,
              std::uint32_t stride, std::vector<SkipPoint> points);

    std::size_t Advance(std::size_t current, std::uint32_t target, Counters* counters = nullptr) const;
    std::uint64_t PositionOffset(const std::vector<std::uint32_t>& frequencies, std::size_t posting) const;
    const std::vector<SkipPoint>& points() const { return points_; }
    std::uint32_t stride() const { return stride_; }
    static std::size_t PointCount(std::size_t postings, std::uint32_t stride);

   private:
    void Initialize(const std::vector<std::uint32_t>& documents, const std::vector<std::uint32_t>& frequencies,
                    bool validate);
    bool BeforeTarget(std::size_t point, std::uint32_t target, Counters* counters) const;

    std::uint32_t stride_ = kDefaultStride;
    std::vector<SkipPoint> points_;
    // Derived once from tf; these offsets are not duplicated in the binary file.
    std::vector<std::uint64_t> position_offsets_;
};

struct SkipDirectory {
    std::uint32_t stride = SkipTable::kDefaultStride;
    std::vector<SkipTable> terms;

    std::uint64_t PointCount() const;
    std::uint64_t ByteSize() const { return 16 + SkipPoint::kSize * PointCount(); }
};

}  // namespace skipping
#endif  // WEBSEARCH_SEARCH_SKIPPING_INCLUDE_SKIP_TABLE_HPP_
