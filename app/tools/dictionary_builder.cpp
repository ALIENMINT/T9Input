#include "T9Core.h"

#include <algorithm>
#include <charconv>
#include <fstream>
#include <iostream>
#include <sstream>
#include <unordered_map>

namespace {
struct SourceEntry { std::string text, pinyin; int frequency; };
std::size_t Utf8Length(std::string_view text) {
    std::size_t count = 0;
    for (unsigned char c : text) if ((c & 0xC0) != 0x80) ++count;
    return count;
}
std::vector<std::size_t> Utf8Boundaries(std::string_view text) {
    std::vector<std::size_t> result;
    for (std::size_t i = 0; i < text.size(); ++i) if ((static_cast<unsigned char>(text[i]) & 0xC0) != 0x80) result.push_back(i);
    result.push_back(text.size());
    return result;
}
}

int main(int argc, char** argv) {
    if (argc < 3) {
        std::cerr << "usage: dictionary_builder <output.bin> <input.yaml/txt>...\n";
        return 2;
    }
    std::size_t max_entries = 120000;
    std::unordered_map<std::string, SourceEntry> entries;
    std::size_t count = 0;
    for (int arg = 2; arg < argc; ++arg) {
        std::string argument = argv[arg];
        if (argument.starts_with("--max-entries=")) {
            std::from_chars(argument.data() + 14, argument.data() + argument.size(), max_entries);
            continue;
        }
        std::ifstream input(argv[arg]);
        if (!input) { std::cerr << "cannot open " << argv[arg] << '\n'; return 1; }
        for (std::string line; std::getline(input, line);) {
            if (line.empty() || line[0] == '#' || line == "---" || line == "...") continue;
            std::vector<std::string> columns;
            std::istringstream row(line);
            for (std::string value; std::getline(row, value, '\t');) columns.push_back(value);
            if (columns.size() < 2 || columns[0].find(':') != std::string::npos) continue;
            int frequency = 1;
            if (columns.size() > 2) {
                auto text = columns[2];
                if (!text.empty() && text.back() == '%') text.pop_back();
                std::from_chars(text.data(), text.data() + text.size(), frequency);
            }
            SourceEntry entry{columns[0], columns[1], std::max(1, frequency)};
            auto entry_key = entry.text + '\t' + entry.pinyin;
            auto found = entries.find(entry_key);
            if (found == entries.end() || found->second.frequency < entry.frequency) entries[std::move(entry_key)] = std::move(entry);
            ++count;
        }
    }
    std::vector<SourceEntry> selected;
    std::vector<SourceEntry> words;
    for (auto& [_, entry] : entries) (Utf8Length(entry.text) == 1 ? selected : words).push_back(std::move(entry));
    std::sort(words.begin(), words.end(), [](const SourceEntry& a, const SourceEntry& b) { return a.frequency > b.frequency; });
    if (selected.size() < max_entries && words.size() > max_entries - selected.size()) words.resize(max_entries - selected.size());
    t9::Dictionary dictionary;
    const auto association_source_count = std::min<std::size_t>(35000, words.size());
    for (std::size_t i = 0; i < association_source_count; ++i) {
        auto boundaries = Utf8Boundaries(words[i].text);
        for (std::size_t chars = 1; chars + 1 < boundaries.size(); ++chars)
            dictionary.AddAssociation(
                words[i].text.substr(boundaries[chars - 1], boundaries[chars] - boundaries[chars - 1]),
                words[i].text.substr(boundaries[chars], boundaries[chars + 1] - boundaries[chars]),
                words[i].frequency);
    }
    selected.insert(selected.end(), std::make_move_iterator(words.begin()), std::make_move_iterator(words.end()));
    for (auto& entry : selected) {
        dictionary.Add(std::move(entry.text), std::move(entry.pinyin), entry.frequency);
    }
    dictionary.Finalize();
    if (!dictionary.Save(argv[1])) { std::cerr << "cannot write output\n"; return 1; }
    std::cout << "selected " << selected.size() << " of " << count << " source entries, " << dictionary.KeyCount() << " indexes\n";
}
