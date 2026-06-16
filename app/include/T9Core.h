#pragma once

#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace t9 {

struct Candidate {
    std::string text;
    std::string pinyin;
    std::int32_t frequency{};
    bool pinyin_choice{};
    std::string digits;
    std::string word_segments;
    std::int32_t total_score{};
    std::int32_t frequency_score{};
    std::int32_t bigram_score{};
    std::int32_t history_score{};
    std::int32_t penalty{};
};

char LetterToDigit(char value);
std::string ToDigits(std::string_view pinyin);
const std::vector<std::string>& SyllablesFor(std::string_view digits);

class Dictionary {
public:
    bool Load(const std::filesystem::path& path);
    bool Save(const std::filesystem::path& path) const;
    void MergeFrom(const Dictionary& other);
    void AddPart(Dictionary&& part);
    void Add(std::string text, std::string pinyin, std::int32_t frequency);
    void AddAssociation(std::string prefix, std::string suffix, std::int32_t frequency);
    void Finalize();
    std::span<const Candidate> Lookup(std::string_view digits) const;
    std::vector<Candidate> Compose(std::string_view digits, std::size_t limit = 40) const;
    std::vector<Candidate> PrefixCandidates(std::string_view digits, std::size_t full_limit = 3, std::size_t limit = 24) const;
    std::span<const Candidate> Associations(std::string_view text) const;
    std::int32_t AssociationFrequency(std::string_view prefix, std::string_view suffix) const;
    std::size_t KeyCount() const;

private:
    struct Range { std::size_t first{}, count{}; bool indirect{}; };
    struct AssociationCandidate { std::string text; std::int32_t frequency{}; };
    std::vector<Candidate> candidates_;
    std::vector<Candidate> lookup_buffer_;
    std::vector<std::uint32_t> prefix_candidates_;
    std::map<std::string, Range, std::less<>> index_;
    std::vector<AssociationCandidate> association_candidates_;
    std::map<std::string, Range, std::less<>> associations_;
    std::unordered_map<std::string, std::vector<Candidate>> building_;
    std::unordered_map<std::string, std::vector<Candidate>> association_building_;
    std::vector<std::unique_ptr<Dictionary>> parts_;
};

class Engine {
public:
    explicit Engine(const Dictionary& dictionary);
    void AddDigit(char digit);
    void AddSeparator();
    void Backspace();
    void Clear();
    void NextPage();
    void PreviousPage();
    void ChoosePinyin(std::string pinyin);
    bool StartAssociation(std::string text);
    void StopAssociation();
    void RememberAssociation(std::string prefix, std::string suffix);
    void RememberSelection(std::string text);
    bool ConsumeCandidate(const Candidate& candidate);
    void LoadHistory(std::unordered_map<std::string, std::string> history);
    void LoadAssociationHistory(std::unordered_map<std::string, std::vector<std::string>> history);
    const std::vector<Candidate>& CurrentCandidates();
    const Candidate* Select(std::size_t slot);
    const std::string& Digits() const { return digits_; }
    std::string LookupDigits() const;
    std::size_t Page() const { return page_; }
    std::size_t PageCount();
    bool IsAssociating() const { return associating_; }
    std::string PreeditPinyin();

private:
    void Rebuild();
    const Dictionary& dictionary_;
    std::string digits_;
    std::string selected_pinyin_;
    std::string association_text_;
    std::unordered_map<std::string, std::string> history_;
    std::unordered_map<std::string, std::size_t> selection_counts_;
    std::unordered_map<std::string, std::vector<std::string>> association_history_;
    std::vector<std::vector<Candidate>> pages_;
    std::size_t page_{};
    bool dirty_{true};
    bool associating_{};
};

} // namespace t9
