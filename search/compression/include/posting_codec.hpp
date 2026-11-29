#ifndef WEBSEARCH_SEARCH_COMPRESSION_INCLUDE_POSTING_CODEC_HPP_
#define WEBSEARCH_SEARCH_COMPRESSION_INCLUDE_POSTING_CODEC_HPP_

#include <cstdint>
#include <string>
#include <vector>

namespace compression {

enum class Encoding : std::uint32_t { kRaw32 = 0, kVariableByte = 1 };

struct Coordinates {
    std::vector<std::uint32_t> frequencies;
    // Concatenated posting positions; frequencies give each posting's slice length.
    std::vector<std::uint32_t> positions;
    bool operator==(const Coordinates&) const = default;
};

struct PostingBlock {
    std::vector<std::uint32_t> documents;
    Coordinates coordinates;
    bool operator==(const PostingBlock&) const = default;
};

struct ScanResult {
    std::uint64_t postings = 0;
    std::uint64_t positions = 0;
    std::uint64_t checksum = 0;
    bool operator==(const ScanResult&) const = default;
};

// Independent fixed-width and gap/Variable Byte codecs. No compression library is used.
class PostingCodec {
   public:
    std::vector<std::uint8_t> Encode(const std::vector<std::uint32_t>& documents, const Coordinates& coordinates,
                                     Encoding encoding) const;
    PostingBlock Decode(const std::vector<std::uint8_t>& bytes, Encoding encoding, std::uint64_t document_count,
                        std::uint64_t posting_count) const;
    // Visits every document, frequency and position without allocating decoded arrays.
    ScanResult Scan(const std::vector<std::uint8_t>& bytes, Encoding encoding, std::uint64_t document_count,
                    std::uint64_t posting_count) const;

    static const char* Name(Encoding encoding);
    static Encoding Parse(const std::string& name);

   private:
    class Reader;
    static void Append(std::vector<std::uint8_t>& bytes, std::uint32_t number, Encoding encoding);
};

}  // namespace compression
#endif  // WEBSEARCH_SEARCH_COMPRESSION_INCLUDE_POSTING_CODEC_HPP_
