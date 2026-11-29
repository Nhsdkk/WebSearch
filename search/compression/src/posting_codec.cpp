#include "posting_codec.hpp"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <vector>

namespace compression {

class PostingCodec::Reader {
   public:
    Reader(const std::vector<std::uint8_t>& bytes, Encoding encoding, std::uint64_t documents, std::uint64_t postings,
           bool collect)
        : bytes_(bytes), encoding_(encoding), document_count_(documents), posting_count_(postings), collect_(collect) {}

    PostingBlock Run();
    const ScanResult& summary() const { return summary_; }

   private:
    std::uint32_t Number();
    static std::uint32_t Restore(std::uint32_t gap, std::uint32_t previous, bool first);

    const std::vector<std::uint8_t>& bytes_;
    Encoding encoding_;
    std::uint64_t document_count_;
    std::uint64_t posting_count_;
    bool collect_;
    std::size_t cursor_ = 0;
    ScanResult summary_;
};

std::vector<std::uint8_t> PostingCodec::Encode(const std::vector<std::uint32_t>& documents,
                                               const Coordinates& coordinates, Encoding encoding) const {
    Name(encoding);
    if (coordinates.frequencies.size() != documents.size()) {
        throw std::runtime_error("One term frequency is required per posting");
    }

    std::vector<std::uint8_t> bytes;
    std::size_t position = 0;
    std::uint32_t previous_document = 0;
    for (std::size_t i = 0; i < documents.size(); ++i) {
        const auto document = documents[i];
        const auto frequency = coordinates.frequencies[i];
        if ((i != 0 && document <= previous_document) || document == std::numeric_limits<std::uint32_t>::max() ||
            frequency == 0 || frequency > coordinates.positions.size() - position) {
            throw std::runtime_error("Invalid posting coordinates");
        }
        Append(bytes,
               encoding == Encoding::kRaw32 ? document
               : i == 0                     ? document + 1
                                            : document - previous_document,
               encoding);
        Append(bytes, frequency, encoding);

        std::uint32_t previous_position = 0;
        for (std::uint32_t j = 0; j < frequency; ++j) {
            const auto current = coordinates.positions[position++];
            if ((j != 0 && current <= previous_position) || current == std::numeric_limits<std::uint32_t>::max()) {
                throw std::runtime_error("Positions must be strictly increasing within a posting");
            }
            Append(bytes,
                   encoding == Encoding::kRaw32 ? current
                   : j == 0                     ? current + 1
                                                : current - previous_position,
                   encoding);
            previous_position = current;
        }
        previous_document = document;
    }
    if (position != coordinates.positions.size()) {
        throw std::runtime_error("Unreferenced token positions");
    }
    return bytes;
}

PostingBlock PostingCodec::Decode(const std::vector<std::uint8_t>& bytes, Encoding encoding,
                                  std::uint64_t document_count, std::uint64_t posting_count) const {
    return Reader(bytes, encoding, document_count, posting_count, true).Run();
}

ScanResult PostingCodec::Scan(const std::vector<std::uint8_t>& bytes, Encoding encoding, std::uint64_t document_count,
                              std::uint64_t posting_count) const {
    Reader reader(bytes, encoding, document_count, posting_count, false);
    reader.Run();
    return reader.summary();
}

const char* PostingCodec::Name(Encoding encoding) {
    switch (encoding) {
        case Encoding::kRaw32:
            return "raw32";
        case Encoding::kVariableByte:
            return "vbyte";
    }
    throw std::invalid_argument("Unknown posting encoding");
}

Encoding PostingCodec::Parse(const std::string& name) {
    if (name == "raw32") {
        return Encoding::kRaw32;
    }
    if (name == "vbyte") {
        return Encoding::kVariableByte;
    }
    throw std::invalid_argument("Compression must be raw32 or vbyte");
}

void PostingCodec::Append(std::vector<std::uint8_t>& bytes, std::uint32_t number, Encoding encoding) {
    if (encoding == Encoding::kRaw32) {
        const auto* begin = reinterpret_cast<const std::uint8_t*>(&number);
        bytes.insert(bytes.end(), begin, begin + sizeof(number));
        return;
    }

    do {
        auto byte = static_cast<std::uint8_t>(number & 0x7f);
        number >>= 7;
        if (number != 0) {
            byte |= 0x80;
        }
        bytes.push_back(byte);
    } while (number != 0);
}

PostingBlock PostingCodec::Reader::Run() {
    Name(encoding_);
    const auto minimum = encoding_ == Encoding::kRaw32 ? 12u : 3u;
    if (document_count_ > std::numeric_limits<std::uint32_t>::max() || posting_count_ > document_count_ ||
        posting_count_ > bytes_.size() / minimum) {
        throw std::runtime_error("Invalid coordinate block posting count");
    }

    PostingBlock result;
    std::uint32_t previous_document = 0;
    for (std::uint64_t i = 0; i < posting_count_; ++i) {
        const auto encoded_document = Number();
        const auto document =
            encoding_ == Encoding::kRaw32 ? encoded_document : Restore(encoded_document, previous_document, i == 0);
        const auto frequency = Number();
        const auto width = encoding_ == Encoding::kRaw32 ? 4u : 1u;
        if (document >= document_count_ || (i != 0 && document <= previous_document) || frequency == 0 ||
            frequency > (bytes_.size() - cursor_) / width) {
            throw std::runtime_error("Invalid document ID or term frequency in coordinate block");
        }
        if (collect_) {
            result.documents.push_back(document);
            result.coordinates.frequencies.push_back(frequency);
        }
        ++summary_.postings;
        summary_.checksum += document + static_cast<std::uint64_t>(frequency);

        std::uint32_t previous_position = 0;
        for (std::uint32_t j = 0; j < frequency; ++j) {
            const auto encoded_position = Number();
            const auto position =
                encoding_ == Encoding::kRaw32 ? encoded_position : Restore(encoded_position, previous_position, j == 0);
            if (position == std::numeric_limits<std::uint32_t>::max() || (j != 0 && position <= previous_position)) {
                throw std::runtime_error("Non-increasing token positions");
            }
            if (collect_) {
                result.coordinates.positions.push_back(position);
            }
            ++summary_.positions;
            summary_.checksum += position;
            previous_position = position;
        }
        previous_document = document;
    }
    if (cursor_ != bytes_.size()) {
        throw std::runtime_error("Unreferenced bytes in coordinate block");
    }
    return result;
}

std::uint32_t PostingCodec::Reader::Number() {
    if (encoding_ == Encoding::kRaw32) {
        if (bytes_.size() - cursor_ < sizeof(std::uint32_t)) {
            throw std::runtime_error("Truncated raw integer");
        }
        std::uint32_t number = 0;
        std::memcpy(&number, bytes_.data() + cursor_, sizeof(number));
        cursor_ += sizeof(number);
        return number;
    }

    std::uint32_t number = 0;
    for (unsigned i = 0; i < 5; ++i) {
        if (cursor_ == bytes_.size()) {
            throw std::runtime_error("Truncated Variable Byte integer");
        }
        const auto byte = bytes_[cursor_++];
        const auto payload = byte & 0x7f;
        if (i == 4 && payload > 15) {
            throw std::runtime_error("Variable Byte integer overflow");
        }
        number |= static_cast<std::uint32_t>(payload) << (7 * i);
        if ((byte & 0x80) == 0) {
            if (i != 0 && payload == 0) {
                throw std::runtime_error("Non-canonical Variable Byte integer");
            }
            return number;
        }
    }
    throw std::runtime_error("Variable Byte integer exceeds five bytes");
}

std::uint32_t PostingCodec::Reader::Restore(std::uint32_t gap, std::uint32_t previous, bool first) {
    if (gap == 0 || (!first && gap > std::numeric_limits<std::uint32_t>::max() - previous)) {
        throw std::runtime_error("Invalid coordinate gap");
    }
    return first ? gap - 1 : previous + gap;
}

}  // namespace compression
