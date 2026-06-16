#include "RimeEngine.h"
#include "rime_api.h"
#include <windows.h>
#include <algorithm>

namespace {
std::string PathToUtf8(const std::filesystem::path& path) {
    auto wide = path.wstring();
    int size = WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), nullptr, 0, nullptr, nullptr);
    std::string result(size, '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), result.data(), size, nullptr, nullptr);
    return result;
}
char ToStandardT9(char physical) {
    switch (physical) { case '8': return '2'; case '9': return '3'; case '1': return '7'; case '2': return '8'; case '3': return '9'; default: return physical; }
}
char ToPhysicalT9(char standard) {
    switch (standard) { case '2': return '8'; case '3': return '9'; case '7': return '1'; case '8': return '2'; case '9': return '3'; default: return standard; }
}
}

namespace t9 {
RimeEngine::RimeEngine(const std::filesystem::path& app_directory) {
    library_ = LoadLibraryW((app_directory / L"Rime" / L"rime.dll").c_str());
    if (!library_) return;
    auto get_api = reinterpret_cast<RimeApi* (*)()>(GetProcAddress(static_cast<HMODULE>(library_), "rime_get_api"));
    if (!get_api || !(api_ = get_api())) return;
    auto shared = app_directory / L"Data" / L"Rime" / L"shared", user = app_directory / L"Data" / L"Rime" / L"user";
    std::filesystem::create_directories(shared); std::filesystem::create_directories(user);
    shared_directory_ = PathToUtf8(shared); user_directory_ = PathToUtf8(user);
    RimeTraits traits{}; RIME_STRUCT_INIT(RimeTraits, traits);
    traits.shared_data_dir = shared_directory_.c_str(); traits.user_data_dir = user_directory_.c_str();
    traits.distribution_name = "T9Input"; traits.distribution_code_name = "T9Input";
    traits.distribution_version = "2.1"; traits.app_name = "rime.t9input"; traits.min_log_level = 2; traits.log_dir = "";
    api_->setup(&traits); api_->initialize(&traits);
    if (api_->start_maintenance(false)) api_->join_maintenance_thread();
    session_ = api_->create_session();
    if (session_ && !api_->select_schema(session_, "t9input_wanxiang")) {
        api_->destroy_session(session_);
        session_ = 0;
    }
}
RimeEngine::~RimeEngine() {
    if (api_) { if (session_) api_->destroy_session(session_); api_->finalize(); }
    if (library_) FreeLibrary(static_cast<HMODULE>(library_));
}
void RimeEngine::Process(int keycode) { if (Available()) { api_->process_key(session_, keycode, 0); DrainCommit(); dirty_ = true; } }
void RimeEngine::AddDigit(char digit) { digits_.push_back(digit); Process(ToStandardT9(digit)); }
void RimeEngine::AddSeparator() { if (!digits_.empty()) { digits_.push_back('\''); Process('\''); } }
void RimeEngine::Backspace() { if (!digits_.empty()) { digits_.pop_back(); Process(0xff08); } }
void RimeEngine::Clear() { digits_.clear(); if (Available()) api_->clear_composition(session_); candidates_.clear(); preedit_.clear(); page_ = 0; page_count_ = 1; dirty_ = false; }
void RimeEngine::NextPage() {
    Refresh();
    if (page_ >= 5) return;
    if (Available() && api_->change_page) api_->change_page(session_, False);
    dirty_ = true;
}
void RimeEngine::PreviousPage() { if (Available() && api_->change_page) api_->change_page(session_, True); dirty_ = true; }
void RimeEngine::DrainCommit() {
    if (!Available()) return;
    RimeCommit commit{}; RIME_STRUCT_INIT(RimeCommit, commit);
    while (api_->get_commit(session_, &commit)) { api_->free_commit(&commit); RIME_STRUCT_INIT(RimeCommit, commit); }
}
void RimeEngine::SyncDigitsFromInput() {
    digits_.clear();
    if (!Available() || !api_->get_input) return;
    const char* input = api_->get_input(session_);
    if (!input) return;
    while (*input) digits_.push_back(ToPhysicalT9(*input++));
}
void RimeEngine::Refresh() {
    if (!dirty_ || !Available()) return;
    dirty_ = false; candidates_.clear(); preedit_.clear();
    RimeContext context{}; RIME_STRUCT_INIT(RimeContext, context);
    if (!api_->get_context(session_, &context)) return;
    if (context.composition.preedit) preedit_ = context.composition.preedit;
    page_ = static_cast<std::size_t>((std::max)(0, context.menu.page_no));
    page_count_ = 6;
    for (int i = 0; i < context.menu.num_candidates; ++i) {
        Candidate candidate;
        if (context.menu.candidates[i].text) candidate.text = context.menu.candidates[i].text;
        if (context.menu.candidates[i].comment) candidate.pinyin = context.menu.candidates[i].comment;
        candidate.digits = digits_; candidates_.push_back(std::move(candidate));
    }
    api_->free_context(&context);
}
const std::vector<Candidate>& RimeEngine::CurrentCandidates() { Refresh(); return candidates_; }
const Candidate* RimeEngine::Select(std::size_t slot) {
    Refresh(); if (slot >= candidates_.size()) return nullptr; selected_ = candidates_[slot];
    if (!api_->select_candidate_on_current_page(session_, slot)) return nullptr;
    DrainCommit(); SyncDigitsFromInput(); dirty_ = true; return &selected_;
}
std::size_t RimeEngine::Page() const { const_cast<RimeEngine*>(this)->Refresh(); return page_; }
std::size_t RimeEngine::PageCount() { Refresh(); return page_count_; }
std::string RimeEngine::PreeditPinyin() { Refresh(); return preedit_; }
} // namespace t9
