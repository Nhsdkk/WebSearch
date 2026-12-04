#include "skip_table.hpp"

#include <bit>
#include <cstddef>
#include <cstdint>
#include <istream>
#include <limits>
#include <ostream>
#include <stdexcept>
#include <utility>
#include <vector>

namespace skipping {
static_assert(std::endian::native == std::endian::little, "BIDX requires a little-endian host");

SkipTable::SkipTable(const std::vector<std::uint32_t>& documents, const std::vector<std::uint32_t>& frequencies,
                     std::uint32_t stride)
    : stride_(stride) {
    Initialize(documents, frequencies, false);
}

SkipTable::SkipTable(const std::vector<std::uint32_t>& documents, const std::vector<std::uint32_t>& frequencies,
                     std::uint32_t stride, std::vector<SkipPoint> points)
    : stride_(stride), points_(std::move(points)) {
    Initialize(documents, frequencies, true);
}

std::size_t SkipTable::Advance(std::size_t current, std::uint32_t target, Counters* counters) const {
    const auto first = current / stride_;
    if (first >= points_.size() || !BeforeTarget(first, target, counters)) {
        return current + 1;
    }

    auto left = first;
    auto right = first + 1;
    std::size_t step = 1;
    while (right < points_.size() && BeforeTarget(right, target, counters)) {
        left = right;
        step = step > (points_.size() - first) / 2 ? points_.size() - first : step * 2;
        right = first + step;
    }
    if (right > points_.size()) {
        right = points_.size();
    }
    while (left + 1 < right) {
        const auto middle = left + (right - left) / 2;
        if (BeforeTarget(middle, target, counters)) {
            left = middle;
        } else {
            right = middle;
        }
    }

    const auto destination = points_[left].posting;
    if (counters) {
        ++counters->jumps;
        counters->skipped_postings += destination - current - 1;
    }
    return destination;
}

std::uint64_t SkipTable::PositionOffset(const std::vector<std::uint32_t>& frequencies, std::size_t posting) const {
    if (posting >= frequencies.size()) {
        throw std::runtime_error("Position lookup outside posting list");
    }
    const auto checkpoint = posting / stride_;
    auto offset = checkpoint == 0 ? 0 : position_offsets_.at(checkpoint - 1);
    for (std::size_t i = checkpoint * stride_; i < posting; ++i) {
        offset += frequencies[i];
    }
    return offset;
}

std::size_t SkipTable::PointCount(std::size_t postings, std::uint32_t stride) {
    if (stride == 0) {
        throw std::invalid_argument("Jump stride must be positive");
    }
    return postings == 0 ? 0 : (postings - 1) / stride;
}

void SkipTable::Initialize(const std::vector<std::uint32_t>& documents, const std::vector<std::uint32_t>& frequencies,
                           bool validate) {
    const auto count = PointCount(documents.size(), stride_);
    if ((validate && points_.size() != count) || (!frequencies.empty() && frequencies.size() != documents.size())) {
        throw std::runtime_error("Inconsistent jump table counts");
    }
    points_.reserve(count);
    position_offsets_.reserve(count);

    std::uint64_t position = 0;
    for (std::size_t i = 0; i < documents.size(); ++i) {
        if (i != 0 && documents[i] <= documents[i - 1]) {
            throw std::runtime_error("Jump tables require increasing document IDs");
        }
        if (i != 0 && i % stride_ == 0) {
            if (validate) {
                points_[i / stride_ - 1].Validate(documents[i], i);
            } else {
                points_.push_back({documents[i], static_cast<std::uint32_t>(i)});
            }
            position_offsets_.push_back(position);
        }
        if (!frequencies.empty()) {
            if (frequencies[i] > std::numeric_limits<std::uint64_t>::max() - position) {
                throw std::runtime_error("Coordinate offset overflow");
            }
            position += frequencies[i];
        }
    }
}

bool SkipTable::BeforeTarget(std::size_t point, std::uint32_t target, Counters* counters) const {
    if (counters) {
        ++counters->checkpoint_comparisons;
    }
    return points_[point].document <= target;
}

void SkipPoint::Validate(std::uint32_t expected_document, std::size_t expected_posting) const {
    if (document != expected_document || posting != expected_posting) {
        throw std::runtime_error("Jump checkpoint does not match its posting");
    }
}

std::istream& operator>>(std::istream& input, SkipPoint& point) {
    input.read(reinterpret_cast<char*>(&point.document), sizeof(point.document));
    input.read(reinterpret_cast<char*>(&point.posting), sizeof(point.posting));
    if (!input) {
        throw std::runtime_error("Truncated jump checkpoint");
    }
    return input;
}

std::ostream& operator<<(std::ostream& output, const SkipPoint& point) {
    output.write(reinterpret_cast<const char*>(&point.document), sizeof(point.document));
    output.write(reinterpret_cast<const char*>(&point.posting), sizeof(point.posting));
    return output;
}

std::uint64_t SkipDirectory::PointCount() const {
    std::uint64_t count = 0;
    for (const auto& table : terms) {
        count += table.points().size();
    }
    return count;
}

}  // namespace skipping
