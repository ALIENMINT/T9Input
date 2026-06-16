#pragma once
#include "T9Core.h"
#include <filesystem>
#include <vector>

struct rime_api_t;
namespace t9 {
class RimeEngine {
public:
    explicit RimeEngine(const std::filesystem::path& app_directory);
    ~RimeEngine();
    bool Available() const { return api_ && session_; }
    void AddDigit(char physical_digit); void AddSeparator(); void Backspace(); void Clear();
    void NextPage(); void PreviousPage();
    const std::vector<Candidate>& CurrentCandidates(); const Candidate* Select(std::size_t slot);
    const std::string& Digits() const { return digits_; }
    std::size_t Page() const; std::size_t PageCount(); std::string PreeditPinyin();
    bool HasComposition() const { return !digits_.empty(); }
private:
    void Process(int keycode); void Refresh(); void DrainCommit(); void SyncDigitsFromInput();
    void* library_{}; rime_api_t* api_{}; std::uintptr_t session_{};
    std::string shared_directory_, user_directory_, digits_, preedit_;
    std::vector<Candidate> candidates_; Candidate selected_;
    std::size_t page_{}, page_count_{1}; bool dirty_{true};
};
} // namespace t9
