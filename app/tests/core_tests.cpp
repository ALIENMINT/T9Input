#include "T9Core.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <unordered_set>

namespace {
int failures{};
std::size_t Utf8Length(std::string_view text) {
    return std::count_if(text.begin(), text.end(), [](char value) { return (static_cast<unsigned char>(value) & 0xC0) != 0x80; });
}
void Check(bool condition, const char* name) {
    if (!condition) { std::cerr << "FAIL: " << name << '\n'; ++failures; }
}
}

int main(int argc, char** argv) {
    Check(t9::ToDigits("ni hao") == "64486", "pinyin mapping");
    Check(t9::ToDigits("lü") == t9::ToDigits("lv"), "u umlaut mapping");
    Check(t9::SyllablesFor("6") == std::vector<std::string>({"m", "n", "o"}), "collision 6");
    Check(t9::SyllablesFor("52") == std::vector<std::string>({"ju", "ku", "lu", "lv"}), "collision 52");
    Check(t9::SyllablesFor("426") == std::vector<std::string>({"gun", "guo", "hun", "huo"}), "collision 426");
    Check(t9::SyllablesFor("1486") == std::vector<std::string>({"pian", "piao", "qian", "qiao", "shan", "shao"}), "collision 1486");
    Check(t9::SyllablesFor("34664") == std::vector<std::string>({"xiong", "zhong"}), "collision 34664");

    t9::Dictionary dictionary;
    dictionary.Add("国", "guo", 100);
    dictionary.Add("滚", "gun", 90);
    dictionary.Add("火", "huo", 80);
    dictionary.Add("过", "guo", 70);
    dictionary.Add("你好", "ni hao", 100);
    dictionary.Add("拟好", "ni hao", 90);
    dictionary.Add("你好吗", "ni hao ma", 10000);
    dictionary.Add("明天天气很好", "ming tian tian qi hen hao", 20000);
    dictionary.Add("明天", "ming tian", 100);
    dictionary.Add("上课", "shang ke", 100);
    dictionary.Add("手机", "shou ji", 200);
    dictionary.Add("没电了", "mei dian le", 180);
    dictionary.Add("小句", "xiao ju", 100);
    dictionary.Add("子", "zi", 100);
    dictionary.Add("死", "shi", 100);
    dictionary.Add("情", "qing", 500);
    dictionary.Add("我", "wo", 300);
    dictionary.Add("就", "jiu", 300);
    dictionary.Add("高兴", "gao xing", 5000);
    dictionary.Add("感兴趣", "gan xing qu", 6000);
    dictionary.Add("你", "ni", 50);
    dictionary.Add("泥", "ni", 40);
    dictionary.AddAssociation("你", "好", 100);
    dictionary.AddAssociation("你", "们", 90);
    dictionary.AddAssociation("你", "的", 80);
    dictionary.AddAssociation("你", "说", 70);
    dictionary.AddAssociation("你", "看", 60);
    dictionary.AddAssociation("你", "来", 50);
    dictionary.AddAssociation("你", "呀", 40);
    dictionary.AddAssociation("你", "去", 30);
    dictionary.AddAssociation("你", "呢", 20);
    dictionary.AddAssociation("你", "啊", 10);
    dictionary.AddAssociation("你", "吧", 5);
    for (int i = 0; i < 35; ++i) dictionary.AddAssociation("你", "扩展" + std::to_string(i), 100 - i);
    dictionary.Add("这", "zhe", 1000);
    dictionary.Add("这", "zhei", 1000);
    for (int i = 0; i < 60; ++i) dictionary.Add("前缀候选" + std::to_string(i), "ni haoma", 1000 - i);
    dictionary.Finalize();
    Check(dictionary.Lookup("6").size() == 40, "prefix top-40 index");
    Check(dictionary.Lookup("6448668").size() >= 60, "exact index remains complete");
    t9::Engine engine(dictionary);
    for (char c : std::string("426")) engine.AddDigit(c);
    Check(engine.Select(0) && engine.Select(0)->text == "国", "first slot word");
    Check(engine.Select(1) && engine.Select(1)->pinyin_choice, "pinyin slots");
    engine.RememberSelection("火");
    Check(engine.Select(0) && engine.Select(0)->text == "火", "history first");
    engine.ChoosePinyin("guo");
    Check(engine.Select(0) && engine.Select(0)->text == "国", "pinyin filter");
    engine.Clear();
    for (char c : std::string("64")) engine.AddDigit(c);
    Check(engine.Select(0) && !engine.Select(0)->pinyin_choice && engine.Select(0)->text == "你", "exact syllable character is first word");
    Check(engine.Select(1) && engine.Select(1)->pinyin_choice, "pinyin choices precede remaining words");
    const auto& ni_candidates = engine.CurrentCandidates();
    auto mud = std::find_if(ni_candidates.begin(), ni_candidates.end(), [](const t9::Candidate& value) { return value.text == "泥"; });
    auto prefix_word = std::find_if(ni_candidates.begin(), ni_candidates.end(), [](const t9::Candidate& value) { return value.text == "你好吗"; });
    Check(mud != ni_candidates.end() && (prefix_word == ni_candidates.end() || mud < prefix_word), "exact characters precede prefix words");
    engine.RememberSelection("泥");
    Check(engine.Select(0) && engine.Select(0)->text == "泥", "history remains slot zero");
    engine.Clear();
    for (char c : t9::ToDigits("ming tian")) engine.AddDigit(c);
    Check(engine.Select(0) && engine.Select(0)->text == "明天", "slot zero word precedes multi-character phrase");
    engine.RememberSelection("明天天气很好");
    Check(engine.Select(0) && engine.Select(0)->text == "明天", "multi-character history cannot replace slot zero word");
    engine.Clear();
    engine.AddDigit('1');
    Check(engine.PreeditPinyin() == "PQRS", "single digit preedit does not use prefix candidate pinyin");
    engine.Clear();
    engine.AddDigit('5');
    Check(engine.PreeditPinyin() == "JKL", "single digit preedit uses numeric key letters");
    engine.Clear();
    for (char c : std::string("64486")) engine.AddDigit(c);
    Check(engine.Select(0) && engine.Select(0)->text == "你好", "word lookup");
    Check(engine.PreeditPinyin() == "ni hao", "exact input preedit uses matching pinyin");
    engine.Clear();
    for (char c : t9::ToDigits("shi")) engine.AddDigit(c);
    engine.AddSeparator();
    for (char c : t9::ToDigits("ni")) engine.AddDigit(c);
    Check(std::any_of(engine.CurrentCandidates().begin(), engine.CurrentCandidates().end(),
        [](const t9::Candidate& candidate) { return candidate.text == "死你" && candidate.pinyin == "shi ni"; }), "separator forces shi-ni path");
    Check(std::all_of(engine.CurrentCandidates().begin(), engine.CurrentCandidates().end(),
        [](const t9::Candidate& candidate) { return candidate.pinyin_choice || candidate.pinyin.find(' ') != std::string::npos; }), "separator rejects candidates without forced boundary");
    engine.Clear();
    for (char c : t9::ToDigits("wo jiu gao xing")) engine.AddDigit(c);
    Check(std::any_of(engine.CurrentCandidates().begin(), engine.CurrentCandidates().end(),
        [](const t9::Candidate& candidate) { return candidate.text == "我就高兴" && candidate.pinyin == "wo jiu gao xing"; }), "dynamic decoder keeps gao-xing path");
    engine.Clear();
    for (char c : t9::ToDigits("wo jiu gan xing qu")) engine.AddDigit(c);
    Check(std::any_of(engine.CurrentCandidates().begin(), engine.CurrentCandidates().end(),
        [](const t9::Candidate& candidate) { return candidate.text == "我就感兴趣" && candidate.pinyin == "wo jiu gan xing qu"; }), "dynamic decoder reinterprets path as gan-xing-qu");
    engine.Clear();
    for (char c : t9::ToDigits("ming tian shang ke")) engine.AddDigit(c);
    Check(engine.Select(0) && !engine.Select(0)->text.empty() && !engine.PreeditPinyin().empty(), "arbitrary-length continuous composition");
    Check(engine.Select(0) && engine.Select(0)->text == "明天上课", "continuous composition joins valid adjacent words");
    Check(dictionary.Compose("1111111111111111").empty(), "continuous composition has no meaningless digit fallback");
    auto phone_no_power = dictionary.PrefixCandidates(t9::ToDigits("shou ji mei dian le"));
    Check(std::any_of(phone_no_power.begin(), phone_no_power.end(),
        [](const t9::Candidate& candidate) { return candidate.text == "手机没电了" && candidate.word_segments == "手机 | 没电了"; }),
        "sentence candidate is composed from valid word segments");
    engine.Clear();
    for (char c : t9::ToDigits("xiao ju zi")) engine.AddDigit(c);
    auto xiao_ju = std::find_if(engine.CurrentCandidates().begin(), engine.CurrentCandidates().end(),
        [](const t9::Candidate& candidate) { return candidate.text == "小句"; });
    Check(xiao_ju != engine.CurrentCandidates().end(), "long input offers downgraded valid prefix");
    if (xiao_ju != engine.CurrentCandidates().end()) Check(engine.ConsumeCandidate(*xiao_ju) && engine.LookupDigits() == t9::ToDigits("zi"), "prefix selection preserves unconsumed suffix");
    Check(engine.StartAssociation("你"), "association starts");
    Check(engine.IsAssociating() && engine.CurrentCandidates().size() == 6 && engine.PageCount() == 5, "association six per page and five pages");
    Check(engine.Select(5) && !engine.Select(5)->text.empty(), "association sixth slot is selectable");
    engine.NextPage();
    Check(engine.CurrentCandidates().size() == 6, "association next page");
    engine.StopAssociation();
    Check(!engine.IsAssociating(), "association stops");
    engine.RememberAssociation("你", "历史");
    engine.StartAssociation("你");
    Check(engine.Select(0) && engine.Select(0)->text == "史", "association history first");
    engine.RememberAssociation("你", "新的");
    Check(engine.Select(0) && engine.Select(0)->text == "的" && engine.Select(1)->text == "史", "association history recency order");
    engine.StartAssociation("我你");
    Check(engine.Select(0) && engine.Select(0)->text == "的", "association uses last character only");

    auto path = std::filesystem::temp_directory_path() / "t9core-test.bin";
    Check(dictionary.Save(path), "dictionary save");
    t9::Dictionary loaded;
    Check(loaded.Load(path) && loaded.Lookup("426").size() == 4, "dictionary load");
    Check(loaded.Associations("你").size() == 30, "association top-30 index load");
    t9::Dictionary composite;
    composite.AddPart(std::move(loaded));
    t9::Dictionary second;
    second.Add("扩展词", "kuo zhan ci", 5000);
    second.Add("上课", "shang ke", 5000);
    second.Finalize();
    composite.AddPart(std::move(second));
    auto extended = composite.Lookup(t9::ToDigits("kuo zhan ci"));
    Check(std::any_of(extended.begin(), extended.end(),
        [](const t9::Candidate& candidate) { return candidate.text == "扩展词"; }), "multiple dictionary parts");
    auto cross_part = composite.Compose(t9::ToDigits("ming tian shang ke"));
    Check(std::any_of(cross_part.begin(), cross_part.end(),
        [](const t9::Candidate& candidate) { return candidate.text == "明天上课"; }), "composition crosses dictionary parts");
    std::filesystem::remove(path);
    if (argc > 1) {
        t9::Dictionary published;
        Check(published.Load(argv[1]), "published dictionary load");
        auto zhe = published.Lookup(t9::ToDigits("zhe"));
        Check(std::any_of(zhe.begin(), zhe.end(), [](const t9::Candidate& candidate) { return candidate.text == "这"; }), "published common pronunciation zhe");
        auto zhei = published.Lookup(t9::ToDigits("zhei"));
        Check(std::any_of(zhei.begin(), zhei.end(), [](const t9::Candidate& candidate) { return candidate.text == "这"; }), "published alternate pronunciation zhei");
        auto zhen = published.Associations("的");
        Check(std::any_of(zhen.begin(), zhen.end(), [](const t9::Candidate& candidate) { return candidate.text == "吗"; }), "published association de-to-ma");
        Check(published.Associations("真的").empty(), "published associations use single character keys only");
        Check(published.Associations("的").size() <= 30, "published associations capped at 30");
        Check(published.Associations("你").size() >= 20, "published common association coverage");
        auto sentence = published.Compose(t9::ToDigits("shou ji fa de fan ka sheng dan jie fang jia shi de guo"));
        Check(!sentence.empty() && !sentence.front().text.empty() && !sentence.front().pinyin.empty(), "published arbitrary-length sentence composition");
        auto class_tomorrow = published.Compose(t9::ToDigits("ming tian shang ke"));
        Check(std::any_of(class_tomorrow.begin(), class_tomorrow.end(),
            [](const t9::Candidate& candidate) { return candidate.text == "明天上课"; }), "published meaningful continuous composition");
        if (argc > 2) {
            std::ifstream source(argv[2]);
            std::unordered_set<std::string> missing;
            for (std::string line; std::getline(source, line);) {
                std::istringstream row(line);
                std::string text, pinyin;
                if (!std::getline(row, text, '\t') || !std::getline(row, pinyin, '\t')) continue;
                if (text.empty() || text[0] == '#') continue;
                auto values = published.Lookup(t9::ToDigits(pinyin));
                if (std::none_of(values.begin(), values.end(), [&](const t9::Candidate& candidate) { return candidate.text == text && candidate.pinyin == pinyin; }))
                    missing.insert(text + "\t" + pinyin);
            }
            if (!missing.empty()) {
                std::cerr << "Missing 8105 entries (" << missing.size() << "):\n";
                std::size_t shown = 0;
                for (const auto& value : missing) { std::cerr << value << '\n'; if (++shown == 20) break; }
            }
            Check(missing.empty(), "all 8105 single-character pronunciations published");
        }
        if (argc > 3) {
            std::ifstream cases(argv[3]);
            std::size_t checked = 0, reasonable = 0;
            auto can_segment = [&](std::string_view expected_text, std::string_view digits) {
                struct State { std::size_t text{}, digits{}; };
                std::vector<State> queue{{0, 0}};
                for (std::size_t cursor = 0; cursor < queue.size() && cursor < 256; ++cursor) {
                    auto state = queue[cursor];
                    if (state.text == expected_text.size() && state.digits == digits.size()) return true;
                    auto values = published.PrefixCandidates(digits.substr(state.digits), 3, 80);
                    for (const auto& value : values) {
                        if (value.digits.empty() || state.digits + value.digits.size() > digits.size()) continue;
                        if (!expected_text.substr(state.text).starts_with(value.text)) continue;
                        State next{state.text + value.text.size(), state.digits + value.digits.size()};
                        if (std::find_if(queue.begin(), queue.end(), [&](const State& item) { return item.text == next.text && item.digits == next.digits; }) == queue.end())
                            queue.push_back(next);
                    }
                }
                return false;
            };
            for (std::string line; std::getline(cases, line);) {
                if (line.empty() || line[0] == '#') continue;
                std::istringstream row(line);
                std::string category, text, pinyin;
                if (!std::getline(row, category, '\t') || !std::getline(row, text, '\t') || !std::getline(row, pinyin, '\t')) continue;
                ++checked;
                auto digits = t9::ToDigits(pinyin);
                auto exact = published.Lookup(digits);
                auto composed = published.Compose(digits, 200);
                bool found = std::any_of(exact.begin(), exact.end(), [&](const t9::Candidate& value) { return value.text == text && t9::ToDigits(value.pinyin) == digits; })
                    || std::any_of(composed.begin(), composed.end(), [&](const t9::Candidate& value) { return value.text == text && t9::ToDigits(value.pinyin) == digits; });
                if (!found) found = can_segment(text, digits);
                if (found) ++reasonable;
                else std::cerr << "Unreasonable common case: " << category << '\t' << text << '\t' << pinyin << '\n';
            }
            Check(checked == 100, "common-case audit contains exactly 100 cases");
            Check(reasonable >= 90, "at least 90 of 100 common cases return a reasonable expected candidate");
        }
        if (argc > 4) {
            std::ifstream cases(argv[4]);
            std::size_t checked = 0, segmentable = 0;
            for (std::string line; std::getline(cases, line);) {
                if (line.empty() || line[0] == '#') continue;
                std::istringstream row(line);
                std::string length, text, pinyin;
                if (!std::getline(row, length, '\t') || !std::getline(row, text, '\t') || !std::getline(row, pinyin, '\t')) continue;
                ++checked;
                Check(Utf8Length(text) == static_cast<std::size_t>(std::stoi(length)), "segmentation phrase declared length matches text");
                auto candidates = published.PrefixCandidates(t9::ToDigits(pinyin), 3, 40);
                if (!candidates.empty() && std::all_of(candidates.begin(), candidates.end(), [](const t9::Candidate& value) {
                    return !value.digits.empty() && t9::ToDigits(value.pinyin) == value.digits;
                })) ++segmentable;
                else std::cerr << "Unsegmentable phrase: " << length << '\t' << text << '\t' << pinyin << '\n';
            }
            Check(checked == 80, "segmentation audit contains 20 phrases for each length from four to seven");
            Check(segmentable >= 76, "at least 95 percent of phrase cases have a legal prefix path");
        }
    }
    if (failures) return 1;
    std::cout << "all native core tests passed\n";
}
