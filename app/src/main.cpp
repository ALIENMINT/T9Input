#include "AdaptiveEngine.h"
#include "../resources/resource.h"

#include <windows.h>
#include <shellapi.h>
#include <UIAutomation.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <regex>
#include <sstream>
#include <thread>

namespace {
constexpr UINT WM_TRAY = WM_APP + 1;
constexpr UINT WM_INPUT_EVENT = WM_APP + 2;
constexpr UINT ID_TOGGLE = 1001, ID_AUTOSTART = 1002, ID_HOTKEY = 1003, ID_RELOAD = 1004, ID_EXIT = 1005;
constexpr UINT ID_GUIDE = 1006;
constexpr UINT ID_DEBUG = 1007;
constexpr UINT ID_HELP = 1008;
constexpr UINT ID_RECORD_TOGGLE = 1401, ID_RECORD_DELETE = 1402, ID_RECORD_SEPARATOR = 1403;
constexpr UINT ID_OFFSET_EDIT = 1404, ID_OFFSET_APPLY = 1405, ID_HORIZONTAL_OFFSET_EDIT = 1406;
constexpr wchar_t kClass[] = L"T9InputWindow";
constexpr wchar_t kSettingsClass[] = L"T9InputSettings";
constexpr wchar_t kMutex[] = L"Local\\T9Input.SingleInstance";
const wchar_t* selection_keys[] = {L"0", L".", L"+", L"-", L"*", L"/"};

std::filesystem::path ExeDirectory() {
    std::wstring path(32768, L'\0');
    path.resize(GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size())));
    return std::filesystem::path(path).parent_path();
}
std::wstring Utf8ToWide(std::string_view text) {
    if (text.empty()) return {};
    int size = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
    std::wstring out(size, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), size);
    return out;
}
void CommitText(std::string_view utf8) {
    auto text = Utf8ToWide(utf8);
    std::vector<INPUT> inputs;
    inputs.reserve(text.size() * 2);
    for (wchar_t c : text) {
        INPUT down{}; down.type = INPUT_KEYBOARD; down.ki.wScan = c; down.ki.dwFlags = KEYEVENTF_UNICODE;
        INPUT up = down; up.ki.dwFlags |= KEYEVENTF_KEYUP;
        inputs.push_back(down); inputs.push_back(up);
    }
    if (!inputs.empty()) SendInput(static_cast<UINT>(inputs.size()), inputs.data(), sizeof(INPUT));
}
void ReplayVirtualKey(UINT key) {
    INPUT inputs[2]{};
    inputs[0].type = INPUT_KEYBOARD; inputs[0].ki.wVk = static_cast<WORD>(key);
    inputs[1] = inputs[0]; inputs[1].ki.dwFlags = KEYEVENTF_KEYUP;
    SendInput(2, inputs, sizeof(INPUT));
}
std::vector<std::string> Utf8Characters(std::string_view text) {
    std::vector<std::string> result;
    for (std::size_t i = 0; i < text.size();) {
        const unsigned char first = static_cast<unsigned char>(text[i]);
        const std::size_t length = first < 0x80 ? 1 : first < 0xE0 ? 2 : first < 0xF0 ? 3 : 4;
        result.emplace_back(text.substr(i, (std::min)(length, text.size() - i)));
        i += length;
    }
    return result;
}
std::string CompactCandidateText(std::string_view text) {
    auto characters = Utf8Characters(text);
    if (characters.size() <= 5) return std::string(text);
    return characters[0] + characters[1] + "…" + characters[characters.size() - 2] + characters.back();
}
void SetAutoStart(bool enabled) {
    HKEY key{};
    if (RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0, nullptr, 0, KEY_SET_VALUE, nullptr, &key, nullptr) != ERROR_SUCCESS) return;
    if (enabled) {
        std::wstring command = L"\"" + (ExeDirectory() / L"T9Input.exe").wstring() + L"\"";
        RegSetValueExW(key, L"T9Input", 0, REG_SZ, reinterpret_cast<const BYTE*>(command.c_str()), static_cast<DWORD>((command.size() + 1) * sizeof(wchar_t)));
    } else RegDeleteValueW(key, L"T9Input");
    RegCloseKey(key);
}

class App {
public:
    int Run(HINSTANCE instance) {
        instance_ = instance;
        mutex_ = CreateMutexW(nullptr, TRUE, kMutex);
        if (!mutex_ || GetLastError() == ERROR_ALREADY_EXISTS) return 0;
        LoadDictionary();
        engine_ = std::make_unique<t9::AdaptiveEngine>(dictionary_, ExeDirectory());
        LoadSettings();
        LoadHistory();
        WNDCLASSEXW wc{sizeof(wc)}; wc.lpfnWndProc = WindowProc; wc.hInstance = instance; wc.lpszClassName = kClass; wc.hCursor = LoadCursor(nullptr, IDC_ARROW); wc.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(IDI_APP_ICON)); wc.hIconSm = wc.hIcon; wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
        RegisterClassExW(&wc);
        WNDCLASSEXW settings_class{sizeof(settings_class)}; settings_class.lpfnWndProc = SettingsProc; settings_class.hInstance = instance; settings_class.lpszClassName = kSettingsClass; settings_class.hCursor = LoadCursor(nullptr, IDC_ARROW); settings_class.hIcon = wc.hIcon; settings_class.hIconSm = wc.hIconSm; settings_class.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
        RegisterClassExW(&settings_class);
        window_ = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, kClass, L"T9Input", WS_POPUP, 0, 0, 480, 200, nullptr, nullptr, instance, this);
        AddTray();
        hook_ = SetWindowsHookExW(WH_KEYBOARD_LL, HookProc, instance, 0);
        automation_thread_ = std::thread([this] { AutomationLoop(); });
        MSG message{};
        while (GetMessageW(&message, nullptr, 0, 0) > 0) { TranslateMessage(&message); DispatchMessageW(&message); }
        if (hook_) UnhookWindowsHookEx(hook_);
        icon_.uFlags = 0; Shell_NotifyIconW(NIM_DELETE, &icon_);
        { std::lock_guard lock(automation_mutex_); automation_stop_ = true; automation_cv_.notify_one(); }
        if (automation_thread_.joinable()) automation_thread_.join();
        return 0;
    }

private:
    static inline App* current_{};
    HINSTANCE instance_{};
    HWND window_{};
    HHOOK hook_{};
    HANDLE mutex_{};
    NOTIFYICONDATAW icon_{};
    std::thread automation_thread_;
    std::mutex automation_mutex_;
    std::condition_variable automation_cv_;
    bool automation_stop_{}, automation_requested_{}, automation_found_{};
    std::uint64_t automation_generation_{}, automation_completed_{};
    POINT automation_position_{};
    HWND automation_foreground_{};
    t9::Dictionary dictionary_;
    std::unique_ptr<t9::AdaptiveEngine> engine_;
    bool enabled_{}, auto_start_{};
    bool show_guide_{}, show_help_{}, debug_mode_{};
    std::filesystem::path history_path_;
    std::filesystem::path association_history_path_;
    struct KeyChord { std::vector<UINT> keys; };
    enum class Recording { None, Toggle, Delete, Separator };
    KeyChord toggle_chord_{{VK_DIVIDE, VK_NUMLOCK}};
    KeyChord delete_chord_{{VK_NUMPAD7}};
    KeyChord separator_chord_{{VK_NUMLOCK}};
    std::array<bool, 256> pressed_{};
    bool toggle_latched_{}, delete_latched_{}, separator_latched_{};
    bool pending_divide_{}, pending_numlock_{};
    HWND settings_window_{};
    HWND toggle_value_{}, delete_value_{}, separator_value_{};
    HWND offset_edit_{}, horizontal_offset_edit_{};
    HFONT settings_font_{}, settings_bold_font_{};
    HBRUSH settings_background_{}, settings_value_background_{};
    Recording recording_{Recording::None};
    std::vector<UINT> recording_keys_;
    UINT suppressed_symbol_key_{};
    int vertical_offset_{}, horizontal_offset_{};
    std::unordered_map<std::string, std::string> history_;
    std::unordered_map<std::string, std::vector<std::string>> association_history_;
    std::string last_committed_text_;

    static std::string KeyToken(UINT key) {
        if (key >= 'A' && key <= 'Z') return std::string(1, static_cast<char>(key));
        if (key >= VK_NUMPAD0 && key <= VK_NUMPAD9) return "Num" + std::to_string(key - VK_NUMPAD0);
        switch (key) {
        case VK_NUMLOCK:return "NumLock"; case VK_DIVIDE:return "Divide"; case VK_MULTIPLY:return "Multiply";
        case VK_SUBTRACT:return "Subtract"; case VK_ADD:return "Add"; case VK_DECIMAL:return "Decimal";
        case VK_BACK:return "Backspace"; case VK_CONTROL:return "Ctrl"; case VK_LCONTROL:return "LeftCtrl";
        case VK_RCONTROL:return "RightCtrl"; case VK_MENU:return "Alt"; case VK_LMENU:return "LeftAlt";
        case VK_RMENU:return "RightAlt"; case VK_SHIFT:return "Shift"; case VK_LSHIFT:return "LeftShift";
        case VK_RSHIFT:return "RightShift"; case VK_ESCAPE:return "Escape"; case VK_RETURN:return "Enter";
        default:return "VK" + std::to_string(key);
        }
    }
    static UINT TokenKey(std::string_view token) {
        if (token.size() == 1 && token[0] >= 'A' && token[0] <= 'Z') return token[0];
        if (token.starts_with("Num") && token.size() == 4 && token[3] >= '0' && token[3] <= '9') return VK_NUMPAD0 + token[3] - '0';
        if (token == "NumLock") return VK_NUMLOCK; if (token == "Divide") return VK_DIVIDE; if (token == "Multiply") return VK_MULTIPLY;
        if (token == "Subtract") return VK_SUBTRACT; if (token == "Add") return VK_ADD; if (token == "Decimal") return VK_DECIMAL;
        if (token == "Backspace") return VK_BACK; if (token == "Ctrl") return VK_CONTROL; if (token == "LeftCtrl") return VK_LCONTROL;
        if (token == "RightCtrl") return VK_RCONTROL; if (token == "Alt") return VK_MENU; if (token == "LeftAlt") return VK_LMENU;
        if (token == "RightAlt") return VK_RMENU; if (token == "Shift") return VK_SHIFT; if (token == "LeftShift") return VK_LSHIFT;
        if (token == "RightShift") return VK_RSHIFT;
        if (token.starts_with("VK")) return static_cast<UINT>(std::stoul(std::string(token.substr(2))));
        return 0;
    }
    static std::wstring ChordText(const KeyChord& chord) {
        auto display = [](UINT key) -> std::wstring {
            if (key >= 'A' && key <= 'Z') return std::wstring(1, static_cast<wchar_t>(key));
            if (key >= VK_NUMPAD0 && key <= VK_NUMPAD9) return L"小键盘 " + std::to_wstring(key - VK_NUMPAD0);
            switch (key) {
            case VK_NUMLOCK:return L"NumLock"; case VK_DIVIDE:return L"小键盘 /"; case VK_MULTIPLY:return L"小键盘 *";
            case VK_SUBTRACT:return L"小键盘 -"; case VK_ADD:return L"小键盘 +"; case VK_DECIMAL:return L"小键盘 .";
            case VK_BACK:return L"退格"; case VK_CONTROL: case VK_LCONTROL: case VK_RCONTROL:return L"Ctrl";
            case VK_MENU: case VK_LMENU: case VK_RMENU:return L"Alt"; case VK_SHIFT: case VK_LSHIFT: case VK_RSHIFT:return L"Shift";
            case VK_ESCAPE:return L"Esc"; case VK_RETURN:return L"Enter"; case VK_SPACE:return L"空格"; case VK_TAB:return L"Tab";
            case VK_LEFT:return L"←"; case VK_UP:return L"↑"; case VK_RIGHT:return L"→"; case VK_DOWN:return L"↓";
            case VK_DELETE:return L"Delete"; case VK_INSERT:return L"Insert"; case VK_HOME:return L"Home"; case VK_END:return L"End";
            case VK_PRIOR:return L"Page Up"; case VK_NEXT:return L"Page Down"; case VK_CAPITAL:return L"Caps Lock";
            case VK_OEM_1:return L";"; case VK_OEM_PLUS:return L"="; case VK_OEM_COMMA:return L","; case VK_OEM_MINUS:return L"-";
            case VK_OEM_PERIOD:return L"."; case VK_OEM_2:return L"/"; case VK_OEM_3:return L"`"; case VK_OEM_4:return L"[";
            case VK_OEM_5:return L"\\"; case VK_OEM_6:return L"]"; case VK_OEM_7:return L"'";
            default:return Utf8ToWide(KeyToken(key));
            }
        };
        std::wstring result;
        for (UINT key : chord.keys) {
            if (!result.empty()) result += L" + ";
            result += display(key);
        }
        return result.empty() ? L"未设置" : result;
    }

    void LoadDictionary() {
        auto data = ExeDirectory() / L"Data";
        std::filesystem::create_directories(data);
        auto dictionary_directory = data / L"Dictionaries";
        std::filesystem::create_directories(dictionary_directory);
        history_path_ = data / L"selection-history.json";
        association_history_path_ = data / L"association-history.json";
        dictionary_ = t9::Dictionary{};
        std::uintmax_t total_size = 0;
        std::size_t loaded = 0;
        for (const auto& entry : std::filesystem::directory_iterator(dictionary_directory)) {
            if (!entry.is_regular_file()) continue;
            auto name = entry.path().filename().wstring();
            if (!name.starts_with(L"T9Input-") || entry.path().extension() != L".bin") continue;
            auto size = entry.file_size();
            if (total_size + size > 50ull * 1024 * 1024) continue;
            t9::Dictionary part;
            if (part.Load(entry.path())) { dictionary_.AddPart(std::move(part)); total_size += size; ++loaded; }
        }
        if (!loaded) {
            dictionary_.Add("你好", "ni hao", 100); dictionary_.Add("中国", "zhong guo", 90); dictionary_.Add("国", "guo", 80); dictionary_.Finalize();
        }
    }
    void LoadHistory() {
        history_.clear();
        std::ifstream input(history_path_, std::ios::binary);
        std::string json((std::istreambuf_iterator<char>(input)), {});
        std::regex pair("\"([123456789]+)\"\\s*:\\s*\"([^\"]*)\"");
        for (std::sregex_iterator it(json.begin(), json.end(), pair), end; it != end; ++it) history_[(*it)[1].str()] = (*it)[2].str();
        engine_->LoadHistory(history_);
        LoadAssociationHistory();
    }
    void LoadAssociationHistory() {
        association_history_.clear();
        std::ifstream input(association_history_path_, std::ios::binary);
        std::string json((std::istreambuf_iterator<char>(input)), {});
        std::regex group("\"([^\"]+)\"\\s*:\\s*\\[([^\\]]*)\\]");
        std::regex value("\"([^\"]+)\"");
        for (std::sregex_iterator it(json.begin(), json.end(), group), end; it != end; ++it) {
            auto body = (*it)[2].str();
            auto key_characters = Utf8Characters((*it)[1].str());
            if (key_characters.empty()) continue;
            auto& values = association_history_[key_characters.back()];
            for (std::sregex_iterator item(body.begin(), body.end(), value), item_end; item != item_end; ++item) {
                auto value_characters = Utf8Characters((*item)[1].str());
                if (value_characters.empty() || std::find(values.begin(), values.end(), value_characters.back()) != values.end()) continue;
                values.push_back(value_characters.back());
                if (values.size() == 30) break;
            }
        }
        engine_->LoadAssociationHistory(association_history_);
    }
    void LoadSettings() {
        std::ifstream input(ExeDirectory() / L"Data" / L"settings.json", std::ios::binary);
        std::string json((std::istreambuf_iterator<char>(input)), {});
        auto enabled = [&](std::string_view name, bool fallback) {
            auto position = json.find("\"" + std::string(name) + "\"");
            if (position == std::string::npos) return fallback;
            auto value = json.find_first_not_of(" \t\r\n:", json.find(':', position) + 1);
            return json.compare(value, 4, "true") == 0;
        };
        auto integer = [&](std::string_view name, int fallback) {
            std::regex field("\"" + std::string(name) + "\"\\s*:\\s*(-?[0-9]+)");
            std::smatch match;
            return std::regex_search(json, match, field) ? std::stoi(match[1].str()) : fallback;
        };
        auto load_chord = [&](std::string_view name, KeyChord& chord) {
            std::regex field("\"" + std::string(name) + "\"\\s*:\\s*\\[([^\\]]*)\\]");
            std::smatch match;
            if (!std::regex_search(json, match, field)) return false;
            std::vector<UINT> keys;
            std::string body = match[1].str();
            std::regex value("\"([^\"]+)\"");
            for (std::sregex_iterator it(body.begin(), body.end(), value), end; it != end; ++it) {
                UINT key = TokenKey((*it)[1].str());
                if (key && std::find(keys.begin(), keys.end(), key) == keys.end()) keys.push_back(key);
            }
            if (!keys.empty()) chord.keys = std::move(keys);
            return !keys.empty();
        };
        auto_start_ = enabled("autoStart", false); show_guide_ = enabled("showGuide", false);
        show_help_ = enabled("showHelp", false); debug_mode_ = enabled("debugMode", false);
        vertical_offset_ = (std::clamp)(integer("verticalOffset", 0), -500, 500);
        horizontal_offset_ = (std::clamp)(integer("horizontalOffset", 0), -500, 500);
        bool current_format = load_chord("toggleKeys", toggle_chord_);
        current_format = load_chord("deleteKeys", delete_chord_) && current_format;
        current_format = load_chord("separatorKeys", separator_chord_) && current_format;
        if (!json.empty() && !current_format) SaveSettings();
    }
    void SaveSettings() {
        auto path = ExeDirectory() / L"Data" / L"settings.json";
        std::ofstream output(path, std::ios::binary | std::ios::trunc);
        auto write_chord = [&](std::string_view name, const KeyChord& chord) {
            output << "  \"" << name << "\": [";
            for (std::size_t i = 0; i < chord.keys.size(); ++i) {
                if (i) output << ", ";
                output << "\"" << KeyToken(chord.keys[i]) << "\"";
            }
            output << "]";
        };
        output << "{\n  \"pageSize\": 6,\n  \"commitMethod\": \"SendInput\",\n  \"theme\": \"Auto\",\n  \"autoStart\": " << (auto_start_ ? "true" : "false") << ",\n  \"showGuide\": " << (show_guide_ ? "true" : "false") << ",\n  \"showHelp\": " << (show_help_ ? "true" : "false") << ",\n  \"debugMode\": " << (debug_mode_ ? "true" : "false") << ",\n  \"verticalOffset\": " << vertical_offset_ << ",\n  \"horizontalOffset\": " << horizontal_offset_ << ",\n";
        write_chord("toggleKeys", toggle_chord_); output << ",\n";
        write_chord("deleteKeys", delete_chord_); output << ",\n";
        write_chord("separatorKeys", separator_chord_); output << "\n}\n";
    }
    void SaveHistory(std::string_view digits, std::string_view text) {
        history_[std::string(digits)] = std::string(text);
        std::ofstream output(history_path_.wstring() + L".tmp", std::ios::binary | std::ios::trunc);
        output << "{\n";
        bool first = true;
        for (const auto& [key, value] : history_) {
            if (!first) output << ",\n";
            output << "  \"" << key << "\":\"" << value << "\""; first = false;
        }
        output << "\n}\n";
        output.close();
        MoveFileExW((history_path_.wstring() + L".tmp").c_str(), history_path_.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
    }
    void RememberAssociation(std::string_view prefix, std::string_view suffix) {
        auto prefix_characters = Utf8Characters(prefix), suffix_characters = Utf8Characters(suffix);
        if (prefix_characters.empty() || suffix_characters.empty()) return;
        auto& values = association_history_[prefix_characters.back()];
        values.erase(std::remove(values.begin(), values.end(), suffix_characters.front()), values.end());
        values.insert(values.begin(), suffix_characters.front());
        if (values.size() > 30) values.resize(30);
        engine_->RememberAssociation(prefix_characters.back(), suffix_characters.front());
    }
    void SaveAssociationHistory() {
        std::ofstream output(association_history_path_.wstring() + L".tmp", std::ios::binary | std::ios::trunc);
        output << "{\n"; bool first_group = true;
        for (const auto& [key, items] : association_history_) {
            if (!first_group) output << ",\n";
            output << "  \"" << key << "\": [";
            for (std::size_t i = 0; i < items.size(); ++i) { if (i) output << ", "; output << "\"" << items[i] << "\""; }
            output << "]"; first_group = false;
        }
        output << "\n}\n"; output.close();
        MoveFileExW((association_history_path_.wstring() + L".tmp").c_str(), association_history_path_.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
    }
    void LearnCommittedText(std::string_view text) {
        auto characters = Utf8Characters(text);
        if (!last_committed_text_.empty() && !characters.empty()) RememberAssociation(last_committed_text_, characters.front());
        for (std::size_t i = 1; i < characters.size(); ++i) RememberAssociation(characters[i - 1], characters[i]);
        last_committed_text_ = characters.empty() ? std::string{} : characters.back();
        SaveAssociationHistory();
    }
    void AddTray() {
        icon_.cbSize = sizeof(icon_); icon_.hWnd = window_; icon_.uID = 1; icon_.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP; icon_.uCallbackMessage = WM_TRAY;
        icon_.hIcon = LoadIconW(instance_, MAKEINTRESOURCEW(IDI_APP_ICON)); wcscpy_s(icon_.szTip, L"T9Input - 普通模式"); Shell_NotifyIconW(NIM_ADD, &icon_);
    }
    static void ToggleNumLockState() {
        INPUT inputs[2]{};
        inputs[0].type = INPUT_KEYBOARD; inputs[0].ki.wVk = VK_NUMLOCK; inputs[0].ki.dwFlags = KEYEVENTF_EXTENDEDKEY;
        inputs[1] = inputs[0]; inputs[1].ki.dwFlags |= KEYEVENTF_KEYUP;
        SendInput(2, inputs, sizeof(INPUT));
    }
    static void EnsureNumLockOn() {
        // Re-synchronize the logical toggle state and the keypad translation state.
        if (GetKeyState(VK_NUMLOCK) & 1) ToggleNumLockState();
        ToggleNumLockState();
    }
    void SetEnabled(bool enabled) {
        if (enabled_ == enabled) return;
        enabled_ = enabled; engine_->Clear(); last_committed_text_.clear();
        EnsureNumLockOn();
        if (enabled_) {
            Position();
        }
        else {
            ShowWindow(window_, SW_HIDE);
        }
        wcscpy_s(icon_.szTip, enabled_ ? L"T9Input - 九宫格模式" : L"T9Input - 普通模式"); icon_.uFlags = NIF_TIP; Shell_NotifyIconW(NIM_MODIFY, &icon_);
        InvalidateRect(window_, nullptr, TRUE);
    }
    void Toggle() { SetEnabled(!enabled_); }
    bool GetGuiCaretPosition(POINT& caret) {
        auto foreground = GetForegroundWindow();
        if (!foreground) return false;
        const DWORD foreground_thread = GetWindowThreadProcessId(foreground, nullptr);
        GUITHREADINFO gui{sizeof(gui)};
        if (GetGUIThreadInfo(foreground_thread, &gui) && gui.hwndCaret) {
            caret = {gui.rcCaret.left, gui.rcCaret.bottom};
            return ClientToScreen(gui.hwndCaret, &caret) != FALSE;
        }
        return false;
    }
    static bool QueryUiaCaretPosition(IUIAutomation* automation, POINT& caret) {
        if (!automation) return false;
        IUIAutomationElement* focused{};
        if (FAILED(automation->GetFocusedElement(&focused)) || !focused) return false;
        IUIAutomationTextPattern* pattern{};
        HRESULT result = focused->GetCurrentPatternAs(UIA_TextPatternId, IID_PPV_ARGS(&pattern));
        focused->Release();
        if (FAILED(result) || !pattern) return false;
        IUIAutomationTextRangeArray* selection{};
        result = pattern->GetSelection(&selection);
        pattern->Release();
        if (FAILED(result) || !selection) return false;
        int length{};
        selection->get_Length(&length);
        IUIAutomationTextRange* range{};
        if (length > 0) selection->GetElement(length - 1, &range);
        selection->Release();
        if (!range) return false;
        SAFEARRAY* rectangles{};
        result = range->GetBoundingRectangles(&rectangles);
        range->Release();
        if (FAILED(result) || !rectangles) return false;
        LONG lower{}, upper{};
        SafeArrayGetLBound(rectangles, 1, &lower); SafeArrayGetUBound(rectangles, 1, &upper);
        double* values{};
        bool found = false;
        if (upper - lower + 1 >= 4 && SUCCEEDED(SafeArrayAccessData(rectangles, reinterpret_cast<void**>(&values)))) {
            const LONG offset = upper - lower + 1 - 4;
            caret = {static_cast<LONG>(values[offset]), static_cast<LONG>(values[offset + 1] + values[offset + 3])};
            found = true;
            SafeArrayUnaccessData(rectangles);
        }
        SafeArrayDestroy(rectangles);
        return found;
    }
    void AutomationLoop() {
        CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        IUIAutomation* automation{};
        CoCreateInstance(CLSID_CUIAutomation, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&automation));
        for (;;) {
            std::unique_lock lock(automation_mutex_);
            automation_cv_.wait(lock, [&] { return automation_stop_ || automation_requested_; });
            if (automation_stop_) break;
            const auto generation = automation_generation_;
            automation_requested_ = false;
            lock.unlock();
            POINT position{};
            HWND foreground = GetForegroundWindow();
            bool found = QueryUiaCaretPosition(automation, position);
            lock.lock();
            automation_position_ = position; automation_foreground_ = foreground; automation_found_ = found; automation_completed_ = generation;
            lock.unlock();
            automation_cv_.notify_all();
        }
        if (automation) automation->Release();
        CoUninitialize();
    }
    bool GetUiaCaretPosition(POINT& caret) {
        std::unique_lock lock(automation_mutex_);
        const auto generation = ++automation_generation_;
        automation_requested_ = true;
        automation_cv_.notify_one();
        automation_cv_.wait_for(lock, std::chrono::milliseconds(12), [&] { return automation_completed_ >= generation; });
        if (!automation_found_ || automation_foreground_ != GetForegroundWindow()) return false;
        caret = automation_position_;
        return true;
    }
    std::array<int, 6> CandidateWidths(int available_width, int dpi) {
        auto scale = [&](int value) { return MulDiv(value, dpi, 96); };
        std::array<int, 6> widths{};
        const auto& candidates = engine_->CurrentCandidates();
        for (std::size_t i = 0; i < widths.size(); ++i) {
            const std::size_t characters = i < candidates.size() ? Utf8Characters(candidates[i].text).size() : 0;
            widths[i] = scale(static_cast<int>(58 + characters * 17));
        }
        const int gap = scale(8), minimum = scale(62);
        int total = gap * 5;
        for (int width : widths) total += width;
        if (total <= available_width) return widths;

        const int alternate_limit = scale(125);
        total = gap * 5;
        for (std::size_t i = 1; i < widths.size(); ++i) {
            widths[i] = (std::max)(minimum, (std::min)(widths[i], alternate_limit));
            total += widths[i];
        }
        widths[0] = (std::max)(minimum, available_width - total);
        return widths;
    }
    void Position() {
        if (!enabled_ || (engine_->Digits().empty() && !engine_->IsAssociating())) {
            ShowWindow(window_, SW_HIDE);
            return;
        }
        POINT caret{};
        bool near_point = GetGuiCaretPosition(caret) || GetUiaCaretPosition(caret) || GetCursorPos(&caret);
        HMONITOR monitor = near_point ? MonitorFromPoint(caret, MONITOR_DEFAULTTONEAREST) : MonitorFromWindow(GetForegroundWindow(), MONITOR_DEFAULTTONEAREST);
        MONITORINFO info{sizeof(info)}; GetMonitorInfoW(monitor, &info);
        const int dpi = GetDpiForWindow(window_);
        const int margin = MulDiv(8, dpi, 96);
        const int maximum_width = info.rcWork.right - info.rcWork.left - margin * 2;
        const int content_margin = MulDiv(32, dpi, 96);
        auto natural_widths = CandidateWidths(maximum_width - content_margin, dpi);
        int candidate_width = MulDiv(8 * 5, dpi, 96);
        for (int item_width : natural_widths) candidate_width += item_width;
        const int width = (std::min)(maximum_width, (std::max)(MulDiv(debug_mode_ ? 900 : 480, dpi, 96), candidate_width + content_margin));
        const bool show_preedit = !engine_->Digits().empty() && !engine_->PreeditPinyin().empty();
        const int height = MulDiv((show_guide_ ? 104 : 12) + (show_preedit ? 24 : 0) + 31 + (show_help_ ? 31 : 8) + (debug_mode_ ? 150 : 0), dpi, 96);
        int x = info.rcWork.right - width - margin, y = info.rcWork.bottom - height - margin;
        if (near_point) {
            x = (std::min)(caret.x + MulDiv(horizontal_offset_, dpi, 96), info.rcWork.right - width);
            y = caret.y + margin + MulDiv(vertical_offset_, dpi, 96);
            if (y + height > info.rcWork.bottom) y = caret.y - height - margin + MulDiv(vertical_offset_, dpi, 96);
        }
        SetWindowRgn(window_, CreateRoundRectRgn(0, 0, width + 1, height + 1, MulDiv(14, dpi, 96), MulDiv(14, dpi, 96)), TRUE);
        x = (std::max)(static_cast<int>(info.rcWork.left), x);
        y = (std::max)(static_cast<int>(info.rcWork.top), y);
        SetWindowPos(window_, HWND_TOPMOST, x, y, width, height, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    }
    void ShowMenu() {
        HMENU menu = CreatePopupMenu();
        AppendMenuW(menu, MF_STRING | (enabled_ ? MF_CHECKED : 0), ID_TOGGLE, enabled_ ? L"关闭九宫格模式" : L"开启九宫格模式");
        AppendMenuW(menu, MF_STRING | (auto_start_ ? MF_CHECKED : 0), ID_AUTOSTART, L"开机自启动");
        AppendMenuW(menu, MF_STRING | (show_guide_ ? MF_CHECKED : 0), ID_GUIDE, L"显示九宫格对照表");
        AppendMenuW(menu, MF_STRING | (show_help_ ? MF_CHECKED : 0), ID_HELP, L"显示操作提示");
        AppendMenuW(menu, MF_STRING | (debug_mode_ ? MF_CHECKED : 0), ID_DEBUG, L"候选调试模式");
        AppendMenuW(menu, MF_STRING, ID_HOTKEY, L"设置快捷键...");
        AppendMenuW(menu, MF_STRING, ID_RELOAD, L"重新加载词库");
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr); AppendMenuW(menu, MF_STRING, ID_EXIT, L"退出");
        POINT point{}; GetCursorPos(&point); SetForegroundWindow(window_); TrackPopupMenu(menu, TPM_RIGHTBUTTON, point.x, point.y, 0, window_, nullptr); DestroyMenu(menu);
    }
    void UpdateSettingsLabels() {
        if (!settings_window_) return;
        SetWindowTextW(toggle_value_, ChordText(toggle_chord_).c_str());
        SetWindowTextW(delete_value_, ChordText(delete_chord_).c_str());
        SetWindowTextW(separator_value_, ChordText(separator_chord_).c_str());
    }
    void ShowHotkeySettings() {
        if (settings_window_) { ShowWindow(settings_window_, SW_SHOW); SetForegroundWindow(settings_window_); return; }
        settings_background_ = CreateSolidBrush(RGB(247, 248, 250));
        settings_value_background_ = CreateSolidBrush(RGB(255, 255, 255));
        settings_font_ = CreateFontW(-16, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Microsoft YaHei UI");
        settings_bold_font_ = CreateFontW(-19, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Microsoft YaHei UI");
        settings_window_ = CreateWindowExW(WS_EX_TOOLWINDOW, kSettingsClass, L"T9Input 快捷键设置",
            WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU, CW_USEDEFAULT, CW_USEDEFAULT, 570, 480, window_, nullptr, instance_, this);
        auto create = [&](const wchar_t* type, const wchar_t* value, DWORD style, int x, int y, int width, int height, UINT id, HFONT font) {
            HWND control = CreateWindowW(type, value, WS_CHILD | WS_VISIBLE | style, x, y, width, height, settings_window_,
                id ? reinterpret_cast<HMENU>(static_cast<UINT_PTR>(id)) : nullptr, instance_, nullptr);
            SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
            return control;
        };
        create(L"STATIC", L"快捷键设置", 0, 24, 20, 300, 30, 0, settings_bold_font_);
        create(L"STATIC", L"点击修改后按下一个或多个按键", 0, 24, 52, 400, 24, 0, settings_font_);
        const wchar_t* names[] = {L"开关快捷键", L"删除快捷键", L"分词快捷键"};
        const UINT ids[] = {ID_RECORD_TOGGLE, ID_RECORD_DELETE, ID_RECORD_SEPARATOR};
        HWND* values[] = {&toggle_value_, &delete_value_, &separator_value_};
        for (int row = 0; row < 3; ++row) {
            const int y = 92 + row * 64;
            create(L"STATIC", names[row], SS_CENTERIMAGE, 24, y, 100, 38, 0, settings_font_);
            *values[row] = create(L"STATIC", L"", SS_CENTERIMAGE | SS_LEFT | WS_BORDER, 132, y, 280, 38, 0, settings_font_);
            create(L"BUTTON", L"修改", BS_PUSHBUTTON, 430, y, 94, 38, ids[row], settings_font_);
        }
        create(L"STATIC", L"上下偏移", SS_CENTERIMAGE, 24, 284, 100, 38, 0, settings_font_);
        offset_edit_ = create(L"EDIT", std::to_wstring(vertical_offset_).c_str(), ES_AUTOHSCROLL | WS_BORDER, 132, 284, 280, 38, ID_OFFSET_EDIT, settings_font_);
        create(L"STATIC", L"左右偏移", SS_CENTERIMAGE, 24, 336, 100, 38, 0, settings_font_);
        horizontal_offset_edit_ = create(L"EDIT", std::to_wstring(horizontal_offset_).c_str(), ES_AUTOHSCROLL | WS_BORDER, 132, 336, 280, 38, ID_HORIZONTAL_OFFSET_EDIT, settings_font_);
        create(L"BUTTON", L"应用偏移", BS_PUSHBUTTON, 430, 310, 94, 38, ID_OFFSET_APPLY, settings_font_);
        create(L"STATIC", L"单位：像素；左右正数向右，上下正数向下。按完松手立即保存，Esc 取消。", 0, 24, 398, 520, 24, 0, settings_font_);
        UpdateSettingsLabels();
        ShowWindow(settings_window_, SW_SHOW); SetForegroundWindow(settings_window_);
    }
    void BeginRecording(Recording recording) {
        recording_ = recording; recording_keys_.clear();
        HWND value = recording == Recording::Toggle ? toggle_value_ : recording == Recording::Delete ? delete_value_ : separator_value_;
        SetWindowTextW(value, L"请按快捷键...");
        SetForegroundWindow(settings_window_);
    }
    void FinishRecording(bool save) {
        if (save && !recording_keys_.empty()) {
            KeyChord* chord = recording_ == Recording::Toggle ? &toggle_chord_ : recording_ == Recording::Delete ? &delete_chord_ : &separator_chord_;
            chord->keys = recording_keys_;
            SaveSettings();
        }
        recording_ = Recording::None; recording_keys_.clear(); UpdateSettingsLabels();
    }
    void ApplyOffsets() {
        auto parse = [](HWND edit, int fallback) {
            wchar_t value[32]{};
            GetWindowTextW(edit, value, static_cast<int>(std::size(value)));
            wchar_t* end{};
            long parsed = wcstol(value, &end, 10);
            return end != value && *end == L'\0' ? (std::clamp)(static_cast<int>(parsed), -500, 500) : fallback;
        };
        vertical_offset_ = parse(offset_edit_, vertical_offset_);
        horizontal_offset_ = parse(horizontal_offset_edit_, horizontal_offset_);
        SetWindowTextW(offset_edit_, std::to_wstring(vertical_offset_).c_str());
        SetWindowTextW(horizontal_offset_edit_, std::to_wstring(horizontal_offset_).c_str());
        SaveSettings();
        if (enabled_) Position();
    }
    bool ChordDown(const KeyChord& chord) const {
        return !chord.keys.empty() && std::all_of(chord.keys.begin(), chord.keys.end(), [&](UINT key) { return key < pressed_.size() && pressed_[key]; });
    }
    static bool ChordContains(const KeyChord& chord, UINT key) {
        return std::find(chord.keys.begin(), chord.keys.end(), key) != chord.keys.end();
    }
    void DeleteInput() {
        if (engine_->IsAssociating()) {
            engine_->StopAssociation();
            last_committed_text_.clear();
            InvalidateRect(window_, nullptr, TRUE);
            Position();
        } else if (!engine_->Digits().empty()) {
            engine_->Backspace(); InvalidateRect(window_, nullptr, TRUE); Position();
        } else ReplayVirtualKey(VK_BACK);
    }
    void AddSeparator() {
        if (!engine_->Digits().empty()) engine_->AddSeparator();
        InvalidateRect(window_, nullptr, TRUE); Position();
    }
    void HandleStandaloneDivide() {
        if (!enabled_) { ReplayVirtualKey(VK_DIVIDE); return; }
        if (engine_->Digits().empty() && !engine_->IsAssociating()) {
            CommitText("，"); last_committed_text_.clear();
        } else HandleKey(VK_DIVIDE);
    }
    bool HandleKey(UINT key) {
        if (key == VK_BACK && engine_->Digits().empty()) return false;
        if (key >= VK_NUMPAD1 && key <= VK_NUMPAD9 && key != VK_NUMPAD7) {
            static constexpr char map[] = {'\0','1','2','3','4','5','6','\0','8','9'}; engine_->AddDigit(map[key - VK_NUMPAD0]);
        }
        else if (key == VK_BACK) engine_->Backspace();
        else if (key == VK_ESCAPE) engine_->Clear();
        else if (key == VK_UP || key == VK_LEFT || key == VK_PRIOR) engine_->PreviousPage();
        else if (key == VK_DOWN || key == VK_RIGHT || key == VK_NEXT) engine_->NextPage();
        else {
            int slot = key == VK_NUMPAD0 ? 0 : key == VK_DECIMAL ? 1 : key == VK_ADD ? 2 : key == VK_SUBTRACT ? 3 : key == VK_MULTIPLY ? 4 : key == VK_DIVIDE ? 5 : -1;
            if (slot >= 0) {
                if (key == VK_NUMPAD0 && engine_->Digits().empty() && !engine_->IsAssociating()) CommitText(" ");
                else if (auto candidate = engine_->Select(slot)) {
                    auto copy = *candidate;
                    if (copy.pinyin_choice) engine_->ChoosePinyin(copy.pinyin);
                    else {
                        auto digits = engine_->LookupDigits();
                        bool was_associating = engine_->IsAssociating();
                        CommitText(copy.text);
                        LearnCommittedText(copy.text);
                        if (!was_associating) { engine_->RememberSelection(copy.text); SaveHistory(digits, copy.text); }
                        if (!engine_->ConsumeCandidate(copy)) engine_->StartAssociation(copy.text);
                    }
                }
            }
        }
        InvalidateRect(window_, nullptr, TRUE);
        Position();
        return true;
    }
    void Paint() {
        PAINTSTRUCT ps{}; HDC target = BeginPaint(window_, &ps);
        RECT client{}; GetClientRect(window_, &client);
        HDC dc = CreateCompatibleDC(target);
        HBITMAP bitmap = CreateCompatibleBitmap(target, client.right, client.bottom);
        auto old_bitmap = SelectObject(dc, bitmap);
        const int dpi = GetDpiForWindow(window_);
        auto s = [&](int value) { return MulDiv(value, dpi, 96); };
        auto color = [](BYTE r, BYTE g, BYTE b) { return RGB(r, g, b); };
        auto fill_round = [&](RECT rect, int radius, COLORREF value, COLORREF border) {
            HBRUSH brush = CreateSolidBrush(value); HPEN pen = CreatePen(PS_SOLID, 1, border);
            auto old_brush = SelectObject(dc, brush); auto old_pen = SelectObject(dc, pen);
            RoundRect(dc, rect.left, rect.top, rect.right, rect.bottom, s(radius), s(radius));
            SelectObject(dc, old_brush); SelectObject(dc, old_pen); DeleteObject(brush); DeleteObject(pen);
        };
        auto text = [&](std::wstring value, RECT rect, UINT format, COLORREF value_color) {
            SetTextColor(dc, value_color); DrawTextW(dc, value.data(), static_cast<int>(value.size()), &rect, format | DT_NOPREFIX);
        };

        SetBkMode(dc, TRANSPARENT);
        HBRUSH background = CreateSolidBrush(color(248, 248, 248));
        FillRect(dc, &client, background);
        DeleteObject(background);
        fill_round({0, 0, client.right, client.bottom}, 14, color(248, 248, 248), color(188, 188, 188));

        HFONT normal = CreateFontW(-s(14), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Microsoft YaHei UI");
        HFONT small_font = CreateFontW(-s(12), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Microsoft YaHei UI");
        auto old_font = SelectObject(dc, normal);

        RECT guide{s(20), s(16), client.right - s(10), s(93)};
        if (show_guide_) fill_round(guide, 6, color(238, 238, 238), color(238, 238, 238));
        const wchar_t* labels[9] = {L"7  分词", L"8  ABC", L"9  DEF", L"4  GHI", L"5  JKL", L"6  MNO", L"1  PQRS", L"2  TUV", L"3  WXYZ"};
        for (int i = 0; i < 9; ++i) {
            int column = i % 3, row = i / 3;
            RECT cell{s(28 + column * 145), s(25 + row * 22), s(155 + column * 145), s(45 + row * 22)};
            if (show_guide_) text(labels[i], cell, DT_CENTER | DT_VCENTER | DT_SINGLELINE, color(80, 80, 80));
        }

        SelectObject(dc, normal);
        const bool associating = engine_->IsAssociating();
        const auto& candidates = engine_->CurrentCandidates();
        const int gap = s(8), left = s(20), right = client.right - s(12);
        const auto preedit = Utf8ToWide(engine_->PreeditPinyin());
        const bool show_preedit = !engine_->Digits().empty() && !preedit.empty();
        const int preedit_y = s(show_guide_ ? 101 : 9);
        if (show_preedit) {
            std::wstring display = preedit;
            std::replace(display.begin(), display.end(), L' ', L'\'');
            display += L"|";
            text(display, {s(20), preedit_y, client.right - s(12), preedit_y + s(22)},
                DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS, color(46, 112, 190));
        }
        const int candidate_y = s(show_guide_ ? 104 : 12) + (show_preedit ? s(24) : 0);
        const auto button_widths = CandidateWidths(right - left, dpi);
        int button_left = left;
        for (std::size_t i = 0; i < 6; ++i) {
            RECT button{button_left, candidate_y, button_left + button_widths[i], candidate_y + s(31)};
            fill_round(button, 5, color(255, 255, 255), color(215, 215, 215));
            std::wstring value = selection_keys[i];
            if (i < candidates.size()) {
                value += L"  ";
                if (candidates[i].pinyin_choice) value += L"[";
                value += Utf8ToWide(candidates[i].text);
                if (candidates[i].pinyin_choice) value += L"]";
            }
            button.left += s(5); button.right -= s(5);
            text(value, button, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS, color(35, 35, 35));
            button_left += button_widths[i] + gap;
        }
        if (show_help_) {
            SelectObject(dc, small_font);
            auto help = associating ? std::wstring(L"0 . + - * / 选择联想    ↑/↓ 翻页")
                : std::wstring(L"0 . + - * / 选择    ") + ChordText(separator_chord_) + L" 分词";
            text(help,
                {s(20), candidate_y + s(38), client.right - s(80), candidate_y + s(61)}, DT_LEFT | DT_VCENTER | DT_SINGLELINE, color(125, 125, 125));
            auto page = L"第 " + std::to_wstring(engine_->Page() + 1) + L" 页";
            text(page, {client.right - s(75), candidate_y + s(38), client.right - s(12), candidate_y + s(61)}, DT_RIGHT | DT_VCENTER | DT_SINGLELINE, color(120, 120, 120));
        }
        if (debug_mode_) {
            int y = candidate_y + s(show_help_ ? 66 : 39);
            for (std::size_t i = 0; i < candidates.size(); ++i) {
                const auto& candidate = candidates[i];
                std::wstring detail = selection_keys[i] + std::wstring(L" ") + Utf8ToWide(candidate.text)
                    + L" | 数字=" + Utf8ToWide(candidate.digits.empty() ? engine_->LookupDigits() : candidate.digits)
                    + L" | 拼音=" + Utf8ToWide(candidate.pinyin)
                    + L" | 分词=" + Utf8ToWide(candidate.word_segments.empty() ? candidate.text : candidate.word_segments)
                    + L" | 总分=" + std::to_wstring(candidate.total_score)
                    + L" 词频=" + std::to_wstring(candidate.frequency_score)
                    + L" bigram=" + std::to_wstring(candidate.bigram_score)
                    + L" 历史=" + std::to_wstring(candidate.history_score)
                    + L" 惩罚=" + std::to_wstring(candidate.penalty);
                text(detail, {s(20), y, client.right - s(12), y + s(22)}, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS, color(75, 75, 75));
                y += s(22);
            }
        }

        BitBlt(target, 0, 0, client.right, client.bottom, dc, 0, 0, SRCCOPY);
        SelectObject(dc, old_font); SelectObject(dc, old_bitmap);
        DeleteObject(normal); DeleteObject(small_font); DeleteObject(bitmap); DeleteDC(dc);
        EndPaint(window_, &ps);
    }
    static UINT Normalize(const KBDLLHOOKSTRUCT& data) {
        if (!(data.flags & LLKHF_EXTENDED)) {
            switch (data.scanCode) { case 0x52:return VK_NUMPAD0; case 0x4F:return VK_NUMPAD1; case 0x50:return VK_NUMPAD2; case 0x51:return VK_NUMPAD3; case 0x4B:return VK_NUMPAD4; case 0x4C:return VK_NUMPAD5; case 0x4D:return VK_NUMPAD6; case 0x47:return VK_NUMPAD7; case 0x48:return VK_NUMPAD8; case 0x49:return VK_NUMPAD9; case 0x53:return VK_DECIMAL; }
        }
        return data.vkCode;
    }
    static LRESULT CALLBACK HookProc(int code, WPARAM wparam, LPARAM lparam) {
        if (code < 0) return CallNextHookEx(nullptr, code, wparam, lparam);
        auto& data = *reinterpret_cast<KBDLLHOOKSTRUCT*>(lparam);
        if (data.flags & LLKHF_INJECTED) return CallNextHookEx(nullptr, code, wparam, lparam);
        bool down = wparam == WM_KEYDOWN || wparam == WM_SYSKEYDOWN, up = wparam == WM_KEYUP || wparam == WM_SYSKEYUP;
        UINT key = Normalize(data);
        if (key < current_->pressed_.size() && down) current_->pressed_[key] = true;
        if (current_->recording_ != Recording::None) {
            if (down && key == VK_ESCAPE) current_->FinishRecording(false);
            else if (down && std::find(current_->recording_keys_.begin(), current_->recording_keys_.end(), key) == current_->recording_keys_.end()) {
                current_->recording_keys_.push_back(key);
                KeyChord preview{current_->recording_keys_};
                HWND value = current_->recording_ == Recording::Toggle ? current_->toggle_value_ : current_->recording_ == Recording::Delete ? current_->delete_value_ : current_->separator_value_;
                SetWindowTextW(value, ChordText(preview).c_str());
            }
            if (key < current_->pressed_.size() && up) current_->pressed_[key] = false;
            if (up && !current_->recording_keys_.empty()
                && std::none_of(current_->recording_keys_.begin(), current_->recording_keys_.end(),
                    [&](UINT recorded) { return recorded < current_->pressed_.size() && current_->pressed_[recorded]; }))
                current_->FinishRecording(true);
            return 1;
        }
        if (ChordContains(current_->toggle_chord_, key)) {
            const bool other_toggle_key_down = std::any_of(current_->toggle_chord_.keys.begin(), current_->toggle_chord_.keys.end(),
                [&](UINT chord_key) { return chord_key != key && chord_key < current_->pressed_.size() && current_->pressed_[chord_key]; });
            if (!current_->enabled_ && key == VK_NUMLOCK && !other_toggle_key_down) {
                if (key < current_->pressed_.size() && up) current_->pressed_[key] = false;
                return CallNextHookEx(nullptr, code, wparam, lparam);
            }
            if (down && key == VK_DIVIDE) current_->pending_divide_ = true;
            if (down && key == VK_NUMLOCK) current_->pending_numlock_ = true;
            if (down && current_->ChordDown(current_->toggle_chord_) && !current_->toggle_latched_) {
                current_->toggle_latched_ = true; current_->pending_divide_ = false; current_->pending_numlock_ = false; current_->Toggle();
            }
            if (up && key == VK_DIVIDE && current_->pending_divide_) {
                current_->pending_divide_ = false; current_->HandleStandaloneDivide();
            }
            if (up && key == VK_NUMLOCK && current_->pending_numlock_) {
                current_->pending_numlock_ = false;
                if (!current_->enabled_) ReplayVirtualKey(VK_NUMLOCK);
                else if (current_->separator_chord_.keys == std::vector<UINT>{VK_NUMLOCK}) current_->AddSeparator();
            }
            if (key < current_->pressed_.size() && up) current_->pressed_[key] = false;
            if (!current_->ChordDown(current_->toggle_chord_)) current_->toggle_latched_ = false;
            return 1;
        }
        if (current_->enabled_ && ChordContains(current_->delete_chord_, key)) {
            if (down && current_->ChordDown(current_->delete_chord_)) { current_->delete_latched_ = true; current_->DeleteInput(); }
            if (key < current_->pressed_.size() && up) current_->pressed_[key] = false;
            if (!current_->ChordDown(current_->delete_chord_)) current_->delete_latched_ = false;
            return 1;
        }
        if (current_->enabled_ && ChordContains(current_->separator_chord_, key)) {
            if (down && current_->ChordDown(current_->separator_chord_) && !current_->separator_latched_) { current_->separator_latched_ = true; current_->AddSeparator(); }
            if (key < current_->pressed_.size() && up) current_->pressed_[key] = false;
            if (!current_->ChordDown(current_->separator_chord_)) current_->separator_latched_ = false;
            return 1;
        }
        if (current_->enabled_ && key == VK_NUMLOCK) {
            if (key < current_->pressed_.size() && up) current_->pressed_[key] = false;
            return 1;
        }
        if (current_->enabled_ && down && key >= 'A' && key <= 'Z') { current_->SetEnabled(false); return CallNextHookEx(nullptr, code, wparam, lparam); }
        bool direction = key == VK_UP || key == VK_DOWN || key == VK_LEFT || key == VK_RIGHT;
        bool selecting = !current_->engine_->Digits().empty() || current_->engine_->IsAssociating();
        bool captured = (key >= VK_NUMPAD0 && key <= VK_NUMPAD9) || key == VK_DIVIDE || key == VK_MULTIPLY || key == VK_SUBTRACT || key == VK_ADD || key == VK_DECIMAL || key == VK_BACK || key == VK_ESCAPE || key == VK_PRIOR || key == VK_NEXT
            || (selecting && direction);
        bool symbol = key == VK_DIVIDE || key == VK_MULTIPLY || key == VK_SUBTRACT || key == VK_ADD || key == VK_DECIMAL;
        if (current_->enabled_ && up && symbol && current_->suppressed_symbol_key_ == key) {
            current_->suppressed_symbol_key_ = 0;
            if (key < current_->pressed_.size()) current_->pressed_[key] = false;
            return 1;
        }
        if (current_->enabled_ && key == VK_DECIMAL && current_->engine_->Digits().empty() && !current_->engine_->IsAssociating()) {
            if (down) { CommitText("."); current_->suppressed_symbol_key_ = key; current_->last_committed_text_.clear(); }
            return 1;
        }
        if (current_->enabled_ && down && current_->engine_->Digits().empty() && !current_->engine_->IsAssociating()) {
            if (key == VK_DIVIDE) { CommitText("，"); current_->suppressed_symbol_key_ = key; return 1; }
            if (key == VK_MULTIPLY) { CommitText("。"); current_->suppressed_symbol_key_ = key; return 1; }
            if (key == VK_SUBTRACT) { CommitText("？"); current_->suppressed_symbol_key_ = key; return 1; }
            if (key == VK_ADD) { CommitText("！"); current_->suppressed_symbol_key_ = key; return 1; }
        }
        if (current_->enabled_ && symbol && current_->engine_->Digits().empty() && !current_->engine_->IsAssociating())
            return CallNextHookEx(nullptr, code, wparam, lparam);
        if (current_->enabled_ && captured) {
            if (down && !current_->HandleKey(key)) return CallNextHookEx(nullptr, code, wparam, lparam);
            if (down && symbol) current_->suppressed_symbol_key_ = key;
            if (key < current_->pressed_.size() && up) current_->pressed_[key] = false;
            return 1;
        }
        if (key < current_->pressed_.size() && up) current_->pressed_[key] = false;
        return CallNextHookEx(nullptr, code, wparam, lparam);
    }
    static LRESULT CALLBACK WindowProc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
        App* app = reinterpret_cast<App*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (message == WM_NCCREATE) { app = static_cast<App*>(reinterpret_cast<CREATESTRUCTW*>(lparam)->lpCreateParams); SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(app)); current_ = app; }
        if (!app) return DefWindowProcW(hwnd, message, wparam, lparam);
        if (message == WM_PAINT) { app->Paint(); return 0; }
        if (message == WM_TRAY && (lparam == WM_RBUTTONUP || lparam == WM_CONTEXTMENU)) { app->ShowMenu(); return 0; }
        if (message == WM_COMMAND) {
            if (LOWORD(wparam) == ID_TOGGLE) app->Toggle();
            else if (LOWORD(wparam) == ID_AUTOSTART) { app->auto_start_ = !app->auto_start_; SetAutoStart(app->auto_start_); app->SaveSettings(); }
            else if (LOWORD(wparam) == ID_GUIDE) { app->show_guide_ = !app->show_guide_; app->SaveSettings(); app->Position(); InvalidateRect(hwnd, nullptr, TRUE); }
            else if (LOWORD(wparam) == ID_HELP) { app->show_help_ = !app->show_help_; app->SaveSettings(); app->Position(); InvalidateRect(hwnd, nullptr, TRUE); }
            else if (LOWORD(wparam) == ID_DEBUG) { app->debug_mode_ = !app->debug_mode_; app->SaveSettings(); app->Position(); InvalidateRect(hwnd, nullptr, TRUE); }
            else if (LOWORD(wparam) == ID_RELOAD) { app->LoadDictionary(); app->engine_ = std::make_unique<t9::AdaptiveEngine>(app->dictionary_, ExeDirectory()); app->LoadHistory(); InvalidateRect(hwnd, nullptr, TRUE); }
            else if (LOWORD(wparam) == ID_HOTKEY) app->ShowHotkeySettings();
            else if (LOWORD(wparam) == ID_EXIT) DestroyWindow(hwnd);
            return 0;
        }
        if (message == WM_DESTROY) { PostQuitMessage(0); return 0; }
        return DefWindowProcW(hwnd, message, wparam, lparam);
    }
    static LRESULT CALLBACK SettingsProc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
        App* app = reinterpret_cast<App*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (message == WM_NCCREATE) { app = static_cast<App*>(reinterpret_cast<CREATESTRUCTW*>(lparam)->lpCreateParams); SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(app)); }
        if (!app) return DefWindowProcW(hwnd, message, wparam, lparam);
        if (message == WM_COMMAND) {
            if (LOWORD(wparam) == ID_RECORD_TOGGLE) app->BeginRecording(Recording::Toggle);
            else if (LOWORD(wparam) == ID_RECORD_DELETE) app->BeginRecording(Recording::Delete);
            else if (LOWORD(wparam) == ID_RECORD_SEPARATOR) app->BeginRecording(Recording::Separator);
            else if (LOWORD(wparam) == ID_OFFSET_APPLY) app->ApplyOffsets();
            return 0;
        }
        if (message == WM_ERASEBKGND) {
            RECT client{}; GetClientRect(hwnd, &client); FillRect(reinterpret_cast<HDC>(wparam), &client, app->settings_background_);
            return 1;
        }
        if (message == WM_CTLCOLORSTATIC) {
            HDC dc = reinterpret_cast<HDC>(wparam);
            HWND control = reinterpret_cast<HWND>(lparam);
            SetTextColor(dc, RGB(38, 42, 48));
            if (control == app->toggle_value_ || control == app->delete_value_ || control == app->separator_value_) {
                SetBkColor(dc, RGB(255, 255, 255));
                return reinterpret_cast<LRESULT>(app->settings_value_background_);
            }
            SetBkMode(dc, TRANSPARENT);
            return reinterpret_cast<LRESULT>(app->settings_background_);
        }
        if (message == WM_CLOSE) { app->FinishRecording(false); DestroyWindow(hwnd); return 0; }
        if (message == WM_DESTROY) {
            app->settings_window_ = nullptr; app->toggle_value_ = nullptr; app->delete_value_ = nullptr; app->separator_value_ = nullptr;
            app->offset_edit_ = nullptr; app->horizontal_offset_edit_ = nullptr;
            DeleteObject(app->settings_font_); DeleteObject(app->settings_bold_font_); DeleteObject(app->settings_background_); DeleteObject(app->settings_value_background_);
            app->settings_font_ = nullptr; app->settings_bold_font_ = nullptr; app->settings_background_ = nullptr; app->settings_value_background_ = nullptr;
            return 0;
        }
        return DefWindowProcW(hwnd, message, wparam, lparam);
    }
};
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    return App{}.Run(instance);
}
