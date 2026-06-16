#include "T9Core.h"

#include <algorithm>
#include <cctype>
#include <sstream>

namespace t9 {
namespace {
std::size_t Utf8Length(std::string_view text) {
    return static_cast<std::size_t>(std::count_if(text.begin(), text.end(), [](char value) {
        return (static_cast<unsigned char>(value) & 0xC0) != 0x80;
    }));
}
int TextRank(std::string_view text) {
    const auto length = Utf8Length(text);
    return length <= 1 ? 0 : length == 2 ? 1 : 2;
}
std::string LastUtf8Character(std::string_view text) {
    if (text.empty()) return {};
    std::size_t start = text.size() - 1;
    while (start > 0 && (static_cast<unsigned char>(text[start]) & 0xC0) == 0x80) --start;
    return std::string(text.substr(start));
}
std::string SegmentedDigits(std::string_view pinyin) {
    std::string result;
    std::istringstream input{std::string(pinyin)};
    for (std::string syllable; input >> syllable;) {
        if (!result.empty()) result.push_back('\'');
        result += ToDigits(syllable);
    }
    return result;
}
bool MatchesForcedBoundaries(std::string_view input, std::string_view pinyin) {
    if (input.find('\'') == std::string_view::npos) return true;
    const auto segmented = SegmentedDigits(pinyin);
    std::size_t digits = 0;
    for (char value : input) {
        if (value == '\'') {
            if (digits >= segmented.size() || segmented[digits] != '\'') return false;
        } else {
            while (digits < segmented.size() && segmented[digits] == '\'') ++digits;
            ++digits;
        }
    }
    return true;
}
std::string RemainingRawDigits(std::string_view input, std::size_t consumed_digits) {
    std::size_t raw = 0, consumed = 0;
    while (raw < input.size() && consumed < consumed_digits) {
        if (input[raw] != '\'') ++consumed;
        ++raw;
    }
    while (raw < input.size() && input[raw] == '\'') ++raw;
    return std::string(input.substr(raw));
}
}

char LetterToDigit(char c) {
    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (c >= 'a' && c <= 'c') return '8';
    if (c >= 'd' && c <= 'f') return '9';
    if (c >= 'g' && c <= 'i') return '4';
    if (c >= 'j' && c <= 'l') return '5';
    if (c >= 'm' && c <= 'o') return '6';
    if (c >= 'p' && c <= 's') return '1';
    if (c >= 't' && c <= 'v') return '2';
    if (c >= 'w' && c <= 'z') return '3';
    return 0;
}

std::string ToDigits(std::string_view pinyin) {
    std::string result;
    result.reserve(pinyin.size());
    for (std::size_t i = 0; i < pinyin.size(); ++i) {
        unsigned char c = static_cast<unsigned char>(pinyin[i]);
        if (c == 0xC3 && i + 1 < pinyin.size() && (static_cast<unsigned char>(pinyin[i + 1]) == 0xBC || static_cast<unsigned char>(pinyin[i + 1]) == 0x9C)) {
            result.push_back('2'); ++i; continue;
        }
        if (char digit = LetterToDigit(static_cast<char>(c))) result.push_back(digit);
    }
    return result;
}

const std::vector<std::string>& SyllablesFor(std::string_view digits) {
    static const auto index = [] {
        constexpr std::string_view source =
            "m n o ba ca ai bi ci an ao bo bu cu da fa di ei en fo du fu ga ha ge he gu hu ka la ke le ji li ju ku lu lv ma na me ne mi ni mu nu nv ou pa sa re se pi qi ri si pu qu ru su wa ya za ye ze xi yi zi wo yo wu xu yu zu "
            "bai cai ban bao can cao bei cei ben cen bie che cun cuo dan dao fan den fen dou fou dun duo gai hai gan gao han hao gei hei gen hen gou hou gua hua gui hui gun guo hun huo kai lai kan kao lan lao kei lei jia lia jie lie jin lin jiu liu kou lou jue lve jun kun kuo lun luo mai nai man mao nan nao mei nei men nen mie nie min nin miu niu mou nou nun nuo pai sai pan pao ran rao san sao pen ren sen qia sha pie qie she pin qin qiu shu pou rou sou rui sui qun run ruo sun suo tan tao tun tuo wai zai wan yan yao zan zao wei zei wen zen xia zha xie zhe xin yin xiu zhu you zou xue yue xun yun zun zuo "
            "bang cang beng ceng bian biao chan chao chun chuo dang fang deng feng dian diao fiao gang hang geng heng gong hong guai huai guan huan kang lang keng leng jian jiao lian liao jing ling kong long juan kuan luan mang nang meng neng mian miao nian niao ming ning pang rang sang peng reng seng pian piao qian qiao shan shao ping qing shun shuo rong song quan ruan suan tian tiao wang yang zang weng zeng xian xiao zhan zhao xing ying zhun zhuo wong yong zong xuan yuan zuan "
            "biang chang guang huang jiang liang qiang shang xiang zhang xiong zhong";
        std::unordered_map<std::string, std::vector<std::string>> value;
        std::istringstream input{std::string(source)};
        for (std::string syllable; input >> syllable;) value[ToDigits(syllable)].push_back(syllable);
        return value;
    }();
    static const std::vector<std::string> empty;
    auto found = index.find(std::string(digits));
    return found == index.end() ? empty : found->second;
}

Engine::Engine(const Dictionary& dictionary) : dictionary_(dictionary) {}

void Engine::AddDigit(char digit) {
    if (digit >= '1' && digit <= '9' && digit != '7') {
        associating_ = false; association_text_.clear();
        digits_.push_back(digit); page_ = 0; selected_pinyin_.clear(); dirty_ = true;
    }
}
void Engine::AddSeparator() {
    if (!digits_.empty() && digits_.back() != '\'') {
        digits_.push_back('\''); page_ = 0; selected_pinyin_.clear(); dirty_ = true;
    }
}
void Engine::Backspace() {
    if (!digits_.empty()) { digits_.pop_back(); page_ = 0; selected_pinyin_.clear(); dirty_ = true; }
}
void Engine::Clear() { digits_.clear(); selected_pinyin_.clear(); association_text_.clear(); associating_ = false; page_ = 0; dirty_ = true; }
void Engine::NextPage() { if (page_ + 1 < PageCount()) ++page_; }
void Engine::PreviousPage() { if (page_) --page_; }
void Engine::ChoosePinyin(std::string pinyin) { selected_pinyin_ = std::move(pinyin); page_ = 0; dirty_ = true; }
bool Engine::StartAssociation(std::string text) {
    association_text_ = LastUtf8Character(text);
    associating_ = !dictionary_.Associations(association_text_).empty() || association_history_.contains(association_text_);
    digits_.clear(); selected_pinyin_.clear(); page_ = 0; dirty_ = true; return associating_;
}
void Engine::StopAssociation() { associating_ = false; association_text_.clear(); page_ = 0; dirty_ = true; }
void Engine::RememberAssociation(std::string prefix, std::string suffix) {
    prefix = LastUtf8Character(prefix); suffix = LastUtf8Character(suffix);
    if (prefix.empty() || suffix.empty()) return;
    auto& values = association_history_[std::move(prefix)];
    values.erase(std::remove(values.begin(), values.end(), suffix), values.end());
    values.insert(values.begin(), std::move(suffix));
    if (values.size() > 30) values.resize(30);
    dirty_ = true;
}
void Engine::RememberSelection(std::string text) {
    auto key = LookupDigits();
    history_[key] = std::move(text);
    ++selection_counts_[key];
    dirty_ = true;
}
bool Engine::ConsumeCandidate(const Candidate& candidate) {
    const auto lookup = LookupDigits();
    if (candidate.digits.empty() || candidate.digits.size() >= lookup.size()) return false;
    digits_ = RemainingRawDigits(digits_, candidate.digits.size());
    selected_pinyin_.clear();
    associating_ = false;
    association_text_.clear();
    page_ = 0;
    dirty_ = true;
    return true;
}
void Engine::LoadHistory(std::unordered_map<std::string, std::string> history) {
    history_ = std::move(history);
    selection_counts_.clear();
    for (const auto& [key, _] : history_) selection_counts_[key] = 1;
    dirty_ = true;
}
void Engine::LoadAssociationHistory(std::unordered_map<std::string, std::vector<std::string>> history) {
    association_history_.clear();
    for (auto& [prefix, values] : history)
        for (auto it = values.rbegin(); it != values.rend(); ++it) RememberAssociation(prefix, *it);
    dirty_ = true;
}

std::string Engine::LookupDigits() const {
    std::string value;
    for (char c : digits_) if (c != '\'') value.push_back(c);
    return value;
}

const std::vector<Candidate>& Engine::CurrentCandidates() {
    Rebuild();
    return pages_[std::min(page_, pages_.size() - 1)];
}
const Candidate* Engine::Select(std::size_t slot) {
    const auto& page = CurrentCandidates();
    return slot < page.size() ? &page[slot] : nullptr;
}
std::size_t Engine::PageCount() { Rebuild(); return pages_.size(); }
std::string Engine::PreeditPinyin() {
    Rebuild();
    if (!selected_pinyin_.empty()) return selected_pinyin_;
    const auto lookup = LookupDigits();
    for (const auto& page : pages_) for (const auto& candidate : page)
        if (!candidate.pinyin_choice && !candidate.pinyin.empty() && !candidate.digits.empty() && candidate.digits.size() <= lookup.size()) {
            std::string display = candidate.pinyin;
            auto remaining = lookup.substr(candidate.digits.size());
            static constexpr std::string_view groups[] = {
                {}, "PQRS", "TUV", "WXYZ", "GHI", "JKL", "MNO", {}, "ABC", "DEF"
            };
            for (char digit : remaining) {
                if (!display.empty()) display.push_back(' ');
                display += groups[digit - '0'];
            }
            return display;
        }
    static constexpr std::string_view groups[] = {
        {}, "PQRS", "TUV", "WXYZ", "GHI", "JKL", "MNO", {}, "ABC", "DEF"
    };
    std::string display;
    for (char digit : digits_) {
        if (digit == '\'') {
            if (!display.empty() && display.back() != ' ') display.push_back(' ');
            continue;
        }
        if (!display.empty() && display.back() != ' ') display.push_back(' ');
        display += groups[digit - '0'];
    }
    return display;
}

void Engine::Rebuild() {
    if (!dirty_) return;
    dirty_ = false;
    pages_.clear();
    if (associating_) {
        std::vector<Candidate> values;
        if (auto found = association_history_.find(association_text_); found != association_history_.end())
            for (const auto& text : found->second) values.push_back({text, {}, INT32_MAX, false});
        for (const auto& candidate : dictionary_.Associations(association_text_)) {
            if (std::none_of(values.begin(), values.end(), [&](const Candidate& value) { return value.text == candidate.text; }))
                values.push_back(candidate);
            if (values.size() == 30) break;
        }
        for (std::size_t i = 0; i < values.size(); i += 6)
            pages_.emplace_back(values.begin() + i, values.begin() + std::min(i + 6, values.size()));
        if (pages_.empty()) { associating_ = false; pages_.emplace_back(); }
        if (page_ >= pages_.size()) page_ = pages_.size() - 1;
        return;
    }
    std::vector<Candidate> words;
    auto lookup = LookupDigits();
    for (const auto& candidate : dictionary_.Lookup(lookup)) {
        if (!selected_pinyin_.empty() && candidate.pinyin != selected_pinyin_) continue;
        if (!MatchesForcedBoundaries(digits_, candidate.pinyin)) continue;
        auto copy = candidate;
        if (ToDigits(copy.pinyin) == lookup) copy.digits = lookup;
        copy.word_segments = copy.text;
        copy.frequency_score = copy.frequency;
        copy.penalty = copy.frequency < 10 ? 6000 : copy.frequency < 100 ? 1500 : 0;
        copy.total_score = copy.frequency - copy.penalty;
        words.push_back(std::move(copy));
    }
    if (!lookup.empty() && selected_pinyin_.empty()) {
        auto composed = lookup.size() >= 8 ? dictionary_.PrefixCandidates(lookup) : dictionary_.Compose(lookup);
        composed.erase(std::remove_if(composed.begin(), composed.end(), [&](const Candidate& value) {
            return !MatchesForcedBoundaries(digits_, value.pinyin);
        }), composed.end());
        if (!composed.empty())
            words.erase(std::remove_if(words.begin(), words.end(), [&](const Candidate& value) { return ToDigits(value.pinyin) != lookup; }), words.end());
        for (auto& candidate : composed)
            if (std::none_of(words.begin(), words.end(), [&](const Candidate& value) {
                return value.text == candidate.text && value.pinyin == candidate.pinyin && value.digits == candidate.digits && value.word_segments == candidate.word_segments;
            }))
                words.push_back(std::move(candidate));
        const bool allow_low_frequency = selection_counts_[lookup] >= 2;
        std::sort(words.begin(), words.end(), [&](const Candidate& a, const Candidate& b) {
            const bool a_low = a.penalty >= 6000 && !allow_low_frequency, b_low = b.penalty >= 6000 && !allow_low_frequency;
            if (a_low != b_low) return !a_low;
            if (lookup.size() >= 8) {
                const bool a_complete = a.digits.size() == lookup.size(), b_complete = b.digits.size() == lookup.size();
                if (a_complete != b_complete) return a_complete;
                if (a.digits.size() != b.digits.size()) return a.digits.size() > b.digits.size();
                if (a.total_score != b.total_score) return a.total_score > b.total_score;
            }
            const int a_rank = TextRank(a.text), b_rank = TextRank(b.text);
            if (a_rank != b_rank) return a_rank < b_rank;
            const bool a_exact = ToDigits(a.pinyin) == lookup, b_exact = ToDigits(b.pinyin) == lookup;
            if (a_exact != b_exact) return a_exact;
            return a.frequency != b.frequency ? a.frequency > b.frequency : a.text < b.text;
        });
    }

    std::vector<Candidate> pinyin;
    if (selected_pinyin_.empty() && digits_.find('\'') == std::string::npos) {
        const auto& syllables = SyllablesFor(lookup);
        if (syllables.size() > 1) for (const auto& s : syllables) pinyin.push_back({s, s, INT32_MAX, true});
    }
    std::vector<Candidate> first;
    if (!words.empty() && selected_pinyin_.empty() && digits_.find('\'') == std::string::npos) {
        auto preferred = words.begin();
        if (auto h = history_.find(lookup); h != history_.end()) {
            auto found = std::find_if(words.begin(), words.end(), [&](const Candidate& c) { return c.text == h->second; });
            if (found != words.end() && TextRank(found->text) == TextRank(words.front().text)) {
                found->history_score = 100000;
                found->total_score += found->history_score;
                preferred = found;
            }
        }
        first.push_back(*preferred);
        words.erase(preferred);
        while (first.size() < 6 && !pinyin.empty()) { first.push_back(pinyin.front()); pinyin.erase(pinyin.begin()); }
        while (first.size() < 6 && !words.empty()) { first.push_back(words.front()); words.erase(words.begin()); }
        pages_.push_back(std::move(first));
    }
    std::vector<Candidate> remaining;
    remaining.insert(remaining.end(), pinyin.begin(), pinyin.end());
    remaining.insert(remaining.end(), words.begin(), words.end());
    for (std::size_t i = 0; i < remaining.size(); i += 6)
        pages_.emplace_back(remaining.begin() + i, remaining.begin() + std::min(i + 6, remaining.size()));
    if (pages_.empty()) pages_.emplace_back();
    if (page_ >= pages_.size()) page_ = pages_.size() - 1;
}

} // namespace t9
