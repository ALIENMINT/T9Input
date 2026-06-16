#include "AdaptiveEngine.h"
#include "RimeEngine.h"

namespace t9 {
AdaptiveEngine::AdaptiveEngine(const Dictionary& dictionary, const std::filesystem::path& directory)
    : native_(std::make_unique<Engine>(dictionary)), rime_(std::make_unique<RimeEngine>(directory)) {}
AdaptiveEngine::~AdaptiveEngine() = default;
void AdaptiveEngine::AddDigit(char value) { association_mode_ = false; native_->AddDigit(value); if (UsingRime()) rime_->AddDigit(value); }
void AdaptiveEngine::AddSeparator() { native_->AddSeparator(); if (UsingRime()) rime_->AddSeparator(); }
void AdaptiveEngine::Backspace() { native_->Backspace(); if (!association_mode_ && UsingRime()) rime_->Backspace(); }
void AdaptiveEngine::Clear() { association_mode_ = false; native_->Clear(); if (UsingRime()) rime_->Clear(); }
void AdaptiveEngine::NextPage() {
    if (Page() >= 5) return;
    association_mode_ || !UsingRime() ? native_->NextPage() : rime_->NextPage();
}
void AdaptiveEngine::PreviousPage() { association_mode_ || !UsingRime() ? native_->PreviousPage() : rime_->PreviousPage(); }
void AdaptiveEngine::ChoosePinyin(std::string value) { native_->ChoosePinyin(std::move(value)); }
bool AdaptiveEngine::StartAssociation(std::string value) { association_mode_ = native_->StartAssociation(std::move(value)); return association_mode_; }
void AdaptiveEngine::StopAssociation() { association_mode_ = false; native_->StopAssociation(); }
void AdaptiveEngine::RememberAssociation(std::string a, std::string b) { native_->RememberAssociation(std::move(a), std::move(b)); }
void AdaptiveEngine::RememberSelection(std::string value) { native_->RememberSelection(std::move(value)); }
bool AdaptiveEngine::ConsumeCandidate(const Candidate& value) {
    if (association_mode_ || !UsingRime()) return native_->ConsumeCandidate(value);
    native_->Clear();
    return rime_->HasComposition();
}
void AdaptiveEngine::LoadHistory(std::unordered_map<std::string, std::string> value) { native_->LoadHistory(std::move(value)); }
void AdaptiveEngine::LoadAssociationHistory(std::unordered_map<std::string, std::vector<std::string>> value) { native_->LoadAssociationHistory(std::move(value)); }
const std::vector<Candidate>& AdaptiveEngine::CurrentCandidates() { return association_mode_ || !UsingRime() ? native_->CurrentCandidates() : rime_->CurrentCandidates(); }
const Candidate* AdaptiveEngine::Select(std::size_t slot) { return association_mode_ || !UsingRime() ? native_->Select(slot) : rime_->Select(slot); }
const std::string& AdaptiveEngine::Digits() const { return association_mode_ || !UsingRime() ? native_->Digits() : rime_->Digits(); }
std::string AdaptiveEngine::LookupDigits() const { return association_mode_ || !UsingRime() ? native_->LookupDigits() : rime_->Digits(); }
std::size_t AdaptiveEngine::Page() const { return association_mode_ || !UsingRime() ? native_->Page() : rime_->Page(); }
std::size_t AdaptiveEngine::PageCount() { return association_mode_ || !UsingRime() ? native_->PageCount() : rime_->PageCount(); }
bool AdaptiveEngine::IsAssociating() const { return association_mode_ && native_->IsAssociating(); }
std::string AdaptiveEngine::PreeditPinyin() {
    // Rime's T9 prism exposes the numeric code as preedit. The native decoder
    // runs from the same physical digits and provides a readable pinyin path.
    return native_->PreeditPinyin();
}
bool AdaptiveEngine::UsingRime() const { return rime_ && rime_->Available(); }
} // namespace t9
