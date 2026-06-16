#include "AdaptiveEngine.h"

#include <filesystem>
#include <iostream>

int main(int argc, char** argv) {
    if (argc != 3) return 2;
    const std::filesystem::path app_directory{argv[1]};
    t9::Dictionary dictionary;
    if (!dictionary.Load(app_directory / "Data" / "Dictionaries" / "T9Input-core.bin")) return 3;
    t9::AdaptiveEngine engine(dictionary, app_directory);
    for (char digit : std::string(argv[2])) engine.AddDigit(digit);
    std::cout << engine.PreeditPinyin() << '\n';
    return engine.PreeditPinyin().empty() ? 4 : 0;
}
