#include "RimeEngine.h"

#include <filesystem>
#include <iostream>

int main(int argc, char** argv) {
    if (argc < 2 || argc > 4) return 2;
    t9::RimeEngine engine{std::filesystem::path(argv[1])};
    if (!engine.Available()) return 3;
    std::string digits = argc >= 3 ? argv[2] : "64";
    for (char digit : digits) engine.AddDigit(digit);
    const auto& candidates = engine.CurrentCandidates();
    if (candidates.empty()) return 4;
    std::cout << "--- input: " << engine.Digits() << ", preedit: " << engine.PreeditPinyin()
              << ", page: " << engine.Page() + 1 << '/' << engine.PageCount() << " ---\n";
    for (const auto& candidate : candidates) std::cout << candidate.text << '\n';
    if (argc == 4) {
        std::string selections = argv[3];
        for (char selection : selections) {
            if (selection == '>') {
                engine.NextPage();
                std::cout << "--- page: " << engine.Page() + 1 << '/' << engine.PageCount() << " ---\n";
                continue;
            }
            if (selection < '0' || selection > '5') continue;
            auto selected = engine.Select(static_cast<std::size_t>(selection - '0'));
            if (!selected) return 5;
            std::cout << "--- selected: " << selected->text << ", remaining: " << engine.Digits() << " ---\n";
            for (const auto& candidate : engine.CurrentCandidates()) std::cout << candidate.text << '\n';
        }
    }
    return 0;
}
