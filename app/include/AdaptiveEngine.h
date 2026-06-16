#pragma once

#include "T9Core.h"

#include <filesystem>
#include <memory>

namespace t9 {
class RimeEngine;

class AdaptiveEngine {
public:
    AdaptiveEngine(const Dictionary& dictionary, const std::filesystem::path& app_directory);
    ~AdaptiveEngine();
    void AddDigit(char digit); void AddSeparator(); void Backspace(); void Clear();
    void NextPage(); void PreviousPage(); void ChoosePinyin(std::string pinyin);
    bool StartAssociation(std::string text); void StopAssociation();
    void RememberAssociation(std::string prefix, std::string suffix);
    void RememberSelection(std::string text); bool ConsumeCandidate(const Candidate& candidate);
    void LoadHistory(std::unordered_map<std::string, std::string> history);
    void LoadAssociationHistory(std::unordered_map<std::string, std::vector<std::string>> history);
    const std::vector<Candidate>& CurrentCandidates(); const Candidate* Select(std::size_t slot);
    const std::string& Digits() const; std::string LookupDigits() const;
    std::size_t Page() const; std::size_t PageCount(); bool IsAssociating() const;
    std::string PreeditPinyin(); bool UsingRime() const;
private:
    std::unique_ptr<Engine> native_;
    std::unique_ptr<RimeEngine> rime_;
    bool association_mode_{};
};
} // namespace t9
