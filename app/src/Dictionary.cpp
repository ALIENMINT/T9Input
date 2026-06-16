#include "T9Core.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <unordered_set>

namespace t9 {
namespace {
#pragma pack(push, 1)
struct Header { char magic[8]; std::uint32_t version, index_count, candidate_count, prefix_candidate_count, association_index_count, association_candidate_count, strings_size; };
struct DiskIndex { std::uint32_t digits, first, count, flags; };
struct DiskCandidate { std::uint32_t text, pinyin; std::int32_t frequency; };
#pragma pack(pop)
constexpr char magic[8] = {'T','9','D','I','C','T','3','\0'};
}

void Dictionary::Add(std::string text, std::string pinyin, std::int32_t frequency) {
    std::replace(pinyin.begin(), pinyin.end(), '\t', ' ');
    building_[ToDigits(pinyin)].push_back({std::move(text), std::move(pinyin), frequency, false});
}
void Dictionary::AddAssociation(std::string prefix, std::string suffix, std::int32_t frequency) {
    if (!prefix.empty() && !suffix.empty()) association_building_[std::move(prefix)].push_back({std::move(suffix), {}, frequency, false});
}
void Dictionary::MergeFrom(const Dictionary& other) {
    for (const auto& candidate : other.candidates_) Add(candidate.text, candidate.pinyin, candidate.frequency);
    for (const auto& [prefix, range] : other.associations_)
        for (std::size_t i = 0; i < range.count; ++i) {
            const auto& candidate = other.association_candidates_[range.first + i];
            AddAssociation(prefix, candidate.text, candidate.frequency);
        }
}
void Dictionary::AddPart(Dictionary&& part) { parts_.push_back(std::make_unique<Dictionary>(std::move(part))); }
std::size_t Dictionary::KeyCount() const {
    std::size_t count = index_.size();
    for (const auto& part : parts_) count += part->KeyCount();
    return count;
}

void Dictionary::Finalize() {
    candidates_.clear(); prefix_candidates_.clear(); index_.clear();
    std::unordered_map<std::string, std::vector<std::pair<std::uint32_t, Candidate>>> prefixes;
    for (auto& [digits, values] : building_) {
        std::sort(values.begin(), values.end(), [](const Candidate& a, const Candidate& b) {
            return a.frequency != b.frequency ? a.frequency > b.frequency : a.text < b.text;
        });
        std::unordered_set<std::string> seen;
        std::vector<Candidate> unique;
        for (auto& value : values) if (seen.insert(value.text + '\t' + value.pinyin).second) unique.push_back(std::move(value));
        const auto first = candidates_.size();
        index_[digits] = {first, unique.size(), false};
        candidates_.insert(candidates_.end(), std::make_move_iterator(unique.begin()), std::make_move_iterator(unique.end()));
        for (std::size_t length = 1; length < digits.size() && length <= 4; ++length) {
            auto& prefix = prefixes[digits.substr(0, length)];
            for (std::size_t offset = 0; offset < unique.size(); ++offset) prefix.push_back({static_cast<std::uint32_t>(first + offset), candidates_[first + offset]});
        }
    }
    for (auto& [digits, values] : prefixes) {
        if (index_.contains(digits)) continue;
        std::sort(values.begin(), values.end(), [](const auto& a, const auto& b) {
            return a.second.frequency != b.second.frequency ? a.second.frequency > b.second.frequency : a.second.text < b.second.text;
        });
        std::unordered_set<std::string> seen;
        const auto first = prefix_candidates_.size();
        for (const auto& [id, candidate] : values) {
            if (seen.insert(candidate.text).second) prefix_candidates_.push_back(id);
            if (prefix_candidates_.size() - first == 40) break;
        }
        index_[digits] = {first, prefix_candidates_.size() - first, true};
    }
    building_.clear();
    association_candidates_.clear(); associations_.clear();
    for (auto& [prefix, values] : association_building_) {
        std::sort(values.begin(), values.end(), [](const Candidate& a, const Candidate& b) {
            return a.frequency != b.frequency ? a.frequency > b.frequency : a.text < b.text;
        });
        std::unordered_set<std::string> seen;
        const auto first = association_candidates_.size();
        for (auto& value : values) {
            if (seen.insert(value.text).second) association_candidates_.push_back({std::move(value.text), value.frequency});
            if (association_candidates_.size() - first == 30) break;
        }
        associations_[prefix] = {first, association_candidates_.size() - first, false};
    }
    association_building_.clear();
}
std::span<const Candidate> Dictionary::Associations(std::string_view text) const {
    auto found = associations_.find(text);
    auto* self = const_cast<Dictionary*>(this);
    self->lookup_buffer_.clear();
    if (found != associations_.end()) {
        self->lookup_buffer_.reserve(found->second.count);
        for (std::size_t i = 0; i < found->second.count; ++i) {
            const auto& candidate = association_candidates_[found->second.first + i];
            self->lookup_buffer_.push_back({candidate.text, {}, candidate.frequency, false});
        }
    }
    for (const auto& part : parts_) for (const auto& candidate : part->Associations(text)) {
        if (std::none_of(self->lookup_buffer_.begin(), self->lookup_buffer_.end(), [&](const Candidate& value) { return value.text == candidate.text; }))
            self->lookup_buffer_.push_back(candidate);
    }
    std::sort(self->lookup_buffer_.begin(), self->lookup_buffer_.end(), [](const Candidate& a, const Candidate& b) { return a.frequency > b.frequency; });
    if (self->lookup_buffer_.size() > 30) self->lookup_buffer_.resize(30);
    return self->lookup_buffer_;
}
std::int32_t Dictionary::AssociationFrequency(std::string_view prefix, std::string_view suffix) const {
    std::int32_t best{};
    if (auto found = associations_.find(prefix); found != associations_.end())
        for (std::size_t i = 0; i < found->second.count; ++i) {
            const auto& candidate = association_candidates_[found->second.first + i];
            if (candidate.text == suffix) best = (std::max)(best, candidate.frequency);
        }
    for (const auto& part : parts_) best = (std::max)(best, part->AssociationFrequency(prefix, suffix));
    return best;
}

std::span<const Candidate> Dictionary::Lookup(std::string_view digits) const {
    auto found = index_.find(digits);
    auto* self = const_cast<Dictionary*>(this);
    self->lookup_buffer_.clear();
    if (found != index_.end()) {
      if (found->second.indirect) {
        self->lookup_buffer_.reserve(found->second.count);
        for (std::size_t i = 0; i < found->second.count; ++i) self->lookup_buffer_.push_back(candidates_[prefix_candidates_[found->second.first + i]]);
      } else {
        self->lookup_buffer_.insert(self->lookup_buffer_.end(), candidates_.begin() + found->second.first, candidates_.begin() + found->second.first + found->second.count);
      }
    }
    for (const auto& part : parts_) for (const auto& candidate : part->Lookup(digits)) {
        if (std::none_of(self->lookup_buffer_.begin(), self->lookup_buffer_.end(), [&](const Candidate& value) { return value.text == candidate.text && value.pinyin == candidate.pinyin; }))
            self->lookup_buffer_.push_back(candidate);
    }
    std::sort(self->lookup_buffer_.begin(), self->lookup_buffer_.end(), [](const Candidate& a, const Candidate& b) { return a.frequency > b.frequency; });
    return self->lookup_buffer_;
}

std::vector<Candidate> Dictionary::Compose(std::string_view digits, std::size_t limit) const {
    if (digits.empty()) return {};
    auto character_count = [](std::string_view text) {
        return std::count_if(text.begin(), text.end(), [](char value) { return (static_cast<unsigned char>(value) & 0xC0) != 0x80; });
    };
    auto first_character = [](std::string_view text) {
        if (text.empty()) return std::string{};
        std::size_t length = static_cast<unsigned char>(text[0]) < 0x80 ? 1 : static_cast<unsigned char>(text[0]) < 0xE0 ? 2 : static_cast<unsigned char>(text[0]) < 0xF0 ? 3 : 4;
        return std::string(text.substr(0, length));
    };
    auto last_character = [](std::string_view text) {
        if (text.empty()) return std::string{};
        std::size_t start = text.size() - 1;
        while (start && (static_cast<unsigned char>(text[start]) & 0xC0) == 0x80) --start;
        return std::string(text.substr(start));
    };
    struct Path {
        Candidate value;
        std::size_t single_characters{};
        std::size_t segments{};
        std::int64_t source_frequency{};
        std::int64_t bigram{};
        std::int64_t penalty{};
    };
    auto better = [](const Path& a, const Path& b) {
        if (a.single_characters != b.single_characters) return a.single_characters < b.single_characters;
        if (a.segments != b.segments) return a.segments < b.segments;
        const auto a_score = a.source_frequency + a.bigram - a.penalty;
        const auto b_score = b.source_frequency + b.bigram - b.penalty;
        return a_score > b_score;
    };
    std::vector<std::vector<Path>> paths(digits.size() + 1);
    paths[0].push_back({{"", "", 0, false}, 0, 0, 0, 0, 0});
    for (std::size_t start = 0; start < digits.size(); ++start) {
        if (paths[start].empty()) continue;
        for (std::size_t end = start + 1; end <= digits.size() && end - start <= 24; ++end) {
            const auto segment_digits = digits.substr(start, end - start);
            std::vector<Candidate> exact;
            for (const auto& candidate : Lookup(segment_digits)) {
                if (ToDigits(candidate.pinyin) != segment_digits) continue;
                exact.push_back(candidate);
                if (exact.size() == 8) break;
            }
            for (const auto& path : paths[start]) for (const auto& word : exact) {
                Candidate combined{path.value.text + word.text, path.value.pinyin + (path.value.pinyin.empty() ? "" : " ") + word.pinyin,
                    0, false};
                const bool single = character_count(word.text) == 1;
                const auto bigram = path.value.text.empty() ? 0 : AssociationFrequency(last_character(path.value.text), first_character(word.text));
                const auto frequency_score = static_cast<std::int64_t>(std::log1p(static_cast<double>((std::max)(word.frequency, 1))) * 1000.0);
                const auto low_frequency_penalty = word.frequency < 10 ? 6000 : word.frequency < 100 ? 1500 : 0;
                const auto split_penalty = path.value.text.empty() ? 0 : 500;
                combined.digits = std::string(digits);
                combined.word_segments = path.value.word_segments + (path.value.word_segments.empty() ? "" : " | ") + word.text;
                paths[end].push_back({std::move(combined), path.single_characters + single, path.segments + 1,
                    path.source_frequency + frequency_score, path.bigram + static_cast<std::int64_t>(std::log1p(static_cast<double>(bigram)) * 700.0),
                    path.penalty + low_frequency_penalty + split_penalty});
            }
        }
        for (auto& values : paths) if (values.size() > 64) {
            std::partial_sort(values.begin(), values.begin() + 64, values.end(), better);
            values.resize(64);
        }
    }
    auto& complete = paths.back();
    std::sort(complete.begin(), complete.end(), better);
    std::vector<Candidate> result;
    for (auto& path : complete) {
        if (std::any_of(result.begin(), result.end(), [&](const Candidate& value) {
            return value.text == path.value.text && value.pinyin == path.value.pinyin && value.word_segments == path.value.word_segments;
        })) continue;
        const auto quality = path.source_frequency + path.bigram - path.penalty
            - static_cast<std::int64_t>(path.single_characters) * 2500LL - static_cast<std::int64_t>(path.segments - 1) * 500LL;
        path.value.frequency = static_cast<std::int32_t>((std::max<std::int64_t>)(quality, 1));
        path.value.total_score = path.value.frequency;
        path.value.frequency_score = static_cast<std::int32_t>((std::min<std::int64_t>)(path.source_frequency, INT32_MAX));
        path.value.bigram_score = static_cast<std::int32_t>((std::min<std::int64_t>)(path.bigram, INT32_MAX));
        path.value.penalty = static_cast<std::int32_t>((std::min<std::int64_t>)(path.penalty + path.single_characters * 2500 + (path.segments - 1) * 500, INT32_MAX));
        result.push_back(std::move(path.value));
        if (result.size() == limit) break;
    }
    if (result.size() > limit) result.resize(limit);
    return result;
}

std::vector<Candidate> Dictionary::PrefixCandidates(std::string_view digits, std::size_t full_limit, std::size_t limit) const {
    std::vector<Candidate> result;
    for (std::size_t length = digits.size(); length > 0 && result.size() < limit; --length) {
        auto prefix = digits.substr(0, length);
        auto values = Compose(prefix, length == digits.size() ? full_limit : 2);
        for (auto& candidate : values) {
            candidate.digits = std::string(prefix);
            if (std::none_of(result.begin(), result.end(), [&](const Candidate& value) {
                return value.text == candidate.text && value.digits == candidate.digits;
            })) result.push_back(std::move(candidate));
            if (result.size() == limit) break;
        }
    }
    return result;
}

bool Dictionary::Save(const std::filesystem::path& path) const {
    std::ofstream out(path, std::ios::binary);
    if (!out) return false;
    std::string strings(1, '\0');
    std::unordered_map<std::string, std::uint32_t> offsets{{"", 0}};
    auto offset = [&](const std::string& s) {
        auto [it, inserted] = offsets.emplace(s, static_cast<std::uint32_t>(strings.size()));
        if (inserted) { strings += s; strings.push_back('\0'); }
        return it->second;
    };
    std::vector<DiskIndex> indexes;
    for (const auto& [digits, range] : index_) indexes.push_back({offset(digits), static_cast<std::uint32_t>(range.first), static_cast<std::uint32_t>(range.count), range.indirect ? 1u : 0u});
    std::vector<DiskCandidate> candidates;
    for (const auto& c : candidates_) candidates.push_back({offset(c.text), offset(c.pinyin), c.frequency});
    std::vector<DiskIndex> association_indexes;
    for (const auto& [text, range] : associations_) association_indexes.push_back({offset(text), static_cast<std::uint32_t>(range.first), static_cast<std::uint32_t>(range.count), 0});
    std::vector<DiskCandidate> association_candidates;
    for (const auto& c : association_candidates_) association_candidates.push_back({offset(c.text), 0, c.frequency});
    Header h{}; std::memcpy(h.magic, magic, 8); h.version = 1;
    h.index_count = static_cast<std::uint32_t>(indexes.size()); h.candidate_count = static_cast<std::uint32_t>(candidates.size()); h.prefix_candidate_count = static_cast<std::uint32_t>(prefix_candidates_.size());
    h.association_index_count = static_cast<std::uint32_t>(association_indexes.size()); h.association_candidate_count = static_cast<std::uint32_t>(association_candidates.size()); h.strings_size = static_cast<std::uint32_t>(strings.size());
    out.write(reinterpret_cast<const char*>(&h), sizeof h);
    out.write(reinterpret_cast<const char*>(indexes.data()), indexes.size() * sizeof(DiskIndex));
    out.write(reinterpret_cast<const char*>(candidates.data()), candidates.size() * sizeof(DiskCandidate));
    out.write(reinterpret_cast<const char*>(prefix_candidates_.data()), prefix_candidates_.size() * sizeof(std::uint32_t));
    out.write(reinterpret_cast<const char*>(association_indexes.data()), association_indexes.size() * sizeof(DiskIndex));
    out.write(reinterpret_cast<const char*>(association_candidates.data()), association_candidates.size() * sizeof(DiskCandidate));
    out.write(strings.data(), strings.size());
    return out.good();
}

bool Dictionary::Load(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in) return false;
    auto size = in.tellg(); in.seekg(0);
    std::vector<char> data(static_cast<std::size_t>(size));
    if (!in.read(data.data(), size) || data.size() < sizeof(Header)) return false;
    auto* h = reinterpret_cast<const Header*>(data.data());
    if (std::memcmp(h->magic, magic, 8) != 0 || h->version != 1) return false;
    const auto needed = sizeof(Header) + h->index_count * sizeof(DiskIndex) + h->candidate_count * sizeof(DiskCandidate) + h->prefix_candidate_count * sizeof(std::uint32_t)
        + h->association_index_count * sizeof(DiskIndex) + h->association_candidate_count * sizeof(DiskCandidate) + h->strings_size;
    if (needed != data.size()) return false;
    auto* indexes = reinterpret_cast<const DiskIndex*>(data.data() + sizeof(Header));
    auto* disk_candidates = reinterpret_cast<const DiskCandidate*>(indexes + h->index_count);
    auto* disk_prefixes = reinterpret_cast<const std::uint32_t*>(disk_candidates + h->candidate_count);
    auto* association_indexes = reinterpret_cast<const DiskIndex*>(disk_prefixes + h->prefix_candidate_count);
    auto* association_candidates = reinterpret_cast<const DiskCandidate*>(association_indexes + h->association_index_count);
    auto* strings = reinterpret_cast<const char*>(association_candidates + h->association_candidate_count);
    auto valid = [&](std::uint32_t off) { return off < h->strings_size && std::memchr(strings + off, 0, h->strings_size - off); };
    parts_.clear(); candidates_.clear(); prefix_candidates_.assign(disk_prefixes, disk_prefixes + h->prefix_candidate_count); index_.clear();
    for (auto id : prefix_candidates_) if (id >= h->candidate_count) return false;
    for (std::uint32_t i = 0; i < h->candidate_count; ++i) {
        if (!valid(disk_candidates[i].text) || !valid(disk_candidates[i].pinyin)) return false;
        candidates_.push_back({strings + disk_candidates[i].text, strings + disk_candidates[i].pinyin, disk_candidates[i].frequency, false});
    }
    for (std::uint32_t i = 0; i < h->index_count; ++i) {
        auto limit = indexes[i].flags ? prefix_candidates_.size() : candidates_.size();
        if (!valid(indexes[i].digits) || indexes[i].first + indexes[i].count > limit) return false;
        index_[strings + indexes[i].digits] = {indexes[i].first, indexes[i].count, indexes[i].flags != 0};
    }
    association_candidates_.clear(); associations_.clear();
    for (std::uint32_t i = 0; i < h->association_candidate_count; ++i) {
        if (!valid(association_candidates[i].text)) return false;
        association_candidates_.push_back({strings + association_candidates[i].text, association_candidates[i].frequency});
    }
    for (std::uint32_t i = 0; i < h->association_index_count; ++i) {
        if (!valid(association_indexes[i].digits) || association_indexes[i].first + association_indexes[i].count > association_candidates_.size()) return false;
        associations_[strings + association_indexes[i].digits] = {association_indexes[i].first, association_indexes[i].count, false};
    }
    return true;
}

} // namespace t9
