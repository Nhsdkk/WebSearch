#include "index_saver.hpp"

#include <chrono>
#include <cstdint>
#include <fstream>
#include <ios>
#include <limits>
#include <optional>
#include <ostream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "checked_arithmetic.hpp"
#include "index.hpp"
#include "index_format.hpp"

namespace indexing {
using detail::CheckedArithmetic;
using detail::IndexFormat;

struct IndexSaver::Layout {
    IndexFormat::Header header;
    std::vector<IndexFormat::Section> sections;
    std::vector<IndexFormat::CoordinateRecord> blocks;
    std::optional<skipping::SkipDirectory> skips;
};

std::optional<IndexingTimings> IndexSaver::Save(const Index& index, const std::string& path,
                                                std::optional<std::uint64_t> build_nanoseconds,
                                                compression::Encoding encoding,
                                                std::optional<std::uint32_t> skip_stride) const {
    const auto start = std::chrono::steady_clock::now();
    auto timings = index.statistics().indexing;
    if (build_nanoseconds) {
        timings = IndexingTimings{*build_nanoseconds, 0};
    }
    const auto stride =
        skip_stride.value_or(index.skips() ? index.skips()->stride : skipping::SkipTable::kDefaultStride);
    const auto layout = CalculateLayout(index, timings.has_value(), encoding, stride);
    std::ofstream output(path, std::ios::binary);
    if (!output) {
        throw std::runtime_error("Cannot open index for writing: " + path);
    }

    output << layout.header;
    WriteDirectory(output, layout);

    WriteDocuments(output, index.documents());
    WriteTerms(output, index.terms(), layout);
    WritePostings(output, index.terms(), layout);
    WriteStatistics(output, index.statistics());

    if (timings) {
        IndexFormat::IndexingRecord record{timings->build_nanoseconds, timings->write_nanoseconds};
        record.Validate();
        output << record;
    }

    if (index.frequencies()) {
        output.seekp(static_cast<std::streamoff>(IndexFormat::FindSection(layout.sections, 6).offset));
        WriteFrequencies(output, index);
    }
    if (layout.skips) {
        output.seekp(static_cast<std::streamoff>(IndexFormat::FindSection(layout.sections, 7).offset));
        WriteSkips(output, *layout.skips);
    }
    if (build_nanoseconds) {
        output.flush();
        const auto elapsed = std::chrono::steady_clock::now() - start;
        timings->write_nanoseconds = std::chrono::duration_cast<std::chrono::nanoseconds>(elapsed).count();
        const IndexFormat::IndexingRecord record{timings->build_nanoseconds, timings->write_nanoseconds};
        record.Validate();
        output.seekp(static_cast<std::streamoff>(IndexFormat::FindSection(layout.sections, 5).offset));
        output << record;
    }

    output.close();
    if (!output) {
        throw std::runtime_error("Could not finish writing index");
    }
    return timings;
}

IndexSaver::Layout IndexSaver::CalculateLayout(const Index& index, bool include_indexing, compression::Encoding encoding,
                                               std::uint32_t skip_stride) {
    index.ValidateCoordinates();
    if (index.documents().size() > CheckedArithmetic::kMaxUint32) {
        throw std::runtime_error("Too many documents for 32-bit IDs");
    }

    std::uint64_t docs_size = 0;
    for (const auto& doc : index.documents()) {
        docs_size = CheckedArithmetic::Add(docs_size, IndexFormat::DocumentRecord::SizeOf(doc.title, doc.url));
    }

    std::uint64_t terms_size = 0;
    std::uint64_t posting_count = 0;
    for (const auto& term : index.terms()) {
        terms_size = CheckedArithmetic::Add(terms_size, IndexFormat::TermRecord::SizeOf(term.text));
        posting_count = CheckedArithmetic::Add(posting_count, term.postings.size());
    }
    if (posting_count > std::numeric_limits<std::uint64_t>::max() / IndexFormat::PostingRecord::kSize) {
        throw std::runtime_error("Posting size overflow");
    }

    IndexFormat::Header header;
    header.document_count = index.documents().size();
    header.term_count = index.terms().size();
    if (include_indexing) {
        header.minor_version = 1;
        ++header.section_count;
    }
    if (index.frequencies()) {
        if (index.frequencies()->size() != index.terms().size()) {
            throw std::runtime_error("Frequency count mismatch");
        }
        header.minor_version = 2;
        ++header.section_count;
    }

    std::vector<IndexFormat::CoordinateRecord> blocks;
    std::uint64_t postings_size = posting_count * IndexFormat::PostingRecord::kSize;
    if (index.has_coordinates()) {
        header.major_version = 2;
        header.minor_version = 0;
        postings_size = 0;
        for (const auto& term : index.terms()) {
            IndexFormat::CoordinateRecord block{
                compression::PostingCodec{}.Encode(term.postings, term.coordinates, encoding)};
            postings_size = CheckedArithmetic::Add(postings_size, block.kPrefixSize + block.bytes.size());
            blocks.push_back(std::move(block));
        }
    }

    std::optional<skipping::SkipDirectory> skips;
    if (index.has_coordinates() && skip_stride != 0) {
        skips.emplace();
        skips->stride = skip_stride;
        skips->terms.reserve(index.terms().size());
        for (const auto& term : index.terms()) {
            skips->terms.emplace_back(term.postings, term.coordinates.frequencies, skip_stride);
        }
        header.minor_version = 1;
        ++header.section_count;
    }

    const auto docs_offset = header.directory_offset + header.section_count * IndexFormat::Section::kSize;
    const auto terms_offset = CheckedArithmetic::Add(docs_offset, docs_size);
    const auto postings_offset = CheckedArithmetic::Add(terms_offset, terms_size);
    const auto stats_offset = CheckedArithmetic::Add(postings_offset, postings_size);
    header.file_size = CheckedArithmetic::Add(stats_offset, IndexFormat::StatisticsRecord::kSize);

    Layout layout{header,
                  {{1, 0, docs_offset, docs_size, header.document_count},
                   {2, 0, terms_offset, terms_size, header.term_count},
                   {3, index.has_coordinates() ? static_cast<std::uint32_t>(encoding) : 0, postings_offset,
                    postings_size, posting_count},
                   {4, 0, stats_offset, IndexFormat::StatisticsRecord::kSize, 1}},
                  std::move(blocks),
                  std::move(skips)};
    if (include_indexing) {
        layout.sections.push_back({5, 0, header.file_size, IndexFormat::IndexingRecord::kSize, 1});
        layout.header.file_size = CheckedArithmetic::Add(header.file_size, IndexFormat::IndexingRecord::kSize);
    }
    if (index.frequencies()) {
        const auto size = CheckedArithmetic::Add(0, index.terms().size());
        if (size > std::numeric_limits<std::uint64_t>::max() / IndexFormat::FrequencyRecord::kSize) {
            throw std::runtime_error("Frequency size overflow");
        }
        layout.sections.push_back({6, 0, layout.header.file_size, size * IndexFormat::FrequencyRecord::kSize, size});
        layout.header.file_size =
            CheckedArithmetic::Add(layout.header.file_size, size * IndexFormat::FrequencyRecord::kSize);
    }
    if (layout.skips) {
        const auto size = layout.skips->ByteSize();
        layout.sections.push_back({7, 0, layout.header.file_size, size, layout.skips->PointCount()});
        layout.header.file_size = CheckedArithmetic::Add(layout.header.file_size, size);
    }
    return layout;
}

void IndexSaver::WriteDirectory(std::ostream& out, const Layout& layout) {
    for (const auto& section : layout.sections) {
        out << section;
    }
}

void IndexSaver::WriteDocuments(std::ostream& out, const std::vector<Document>& documents) {
    for (const auto& doc : documents) {
        const IndexFormat::DocumentRecord record{doc.title, doc.url};
        out << record;
    }
}

void IndexSaver::WriteTerms(std::ostream& out, const std::vector<Term>& terms, const Layout& layout) {
    std::uint64_t first_posting = 0;
    for (std::size_t i = 0; i < terms.size(); ++i) {
        const auto& term = terms[i];
        const IndexFormat::TermRecord record{term.text, 0, first_posting, term.postings.size()};
        out << record;
        first_posting += layout.header.major_version == 2
                             ? IndexFormat::CoordinateRecord::kPrefixSize + layout.blocks[i].bytes.size()
                             : term.postings.size();
    }
}

void IndexSaver::WritePostings(std::ostream& out, const std::vector<Term>& terms, const Layout& layout) {
    if (layout.header.major_version == 2) {
        for (const auto& block : layout.blocks) {
            out << block;
        }
        return;
    }
    for (const auto& term : terms) {
        for (DocId doc : term.postings) {
            const IndexFormat::PostingRecord record{doc};
            out << record;
        }
    }
}

void IndexSaver::WriteStatistics(std::ostream& out, const Statistics& statistics) {
    const IndexFormat::StatisticsRecord record{statistics.text_bytes, statistics.token_count,
                                               statistics.token_characters, statistics.term_characters};
    out << record;
}

void IndexSaver::WriteFrequencies(std::ostream& out, const Index& index) {
    std::uint64_t total = 0;
    for (std::size_t i = 0; i < index.terms().size(); ++i) {
        const IndexFormat::FrequencyRecord record{index.frequencies()->at(i)};
        record.Validate(index.terms()[i].postings.size(), index.statistics().token_count);
        total = CheckedArithmetic::Add(total, record.count);
        out << record;
    }
    IndexFormat::FrequencyRecord::ValidateTotal(total, index.statistics().token_count);
}

void IndexSaver::WriteSkips(std::ostream& out, const skipping::SkipDirectory& skips) {
    out << IndexFormat::SkipHeader{skips.stride, skipping::SkipPoint::kSize, skips.PointCount()};
    for (const auto& table : skips.terms) {
        for (const auto& point : table.points()) {
            out << point;
        }
    }
}
}  // namespace indexing
