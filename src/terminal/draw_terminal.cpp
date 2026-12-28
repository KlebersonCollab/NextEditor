#include "app/app.h"
#include "app/panels.h"
#include "code/script_run.h"
#include "platform/files.h"
#include "platform/host.h"
#include "platform/process.h"
#include "settings/settings.h"
#include "terminal/pseudo_console.h"
#include "terminal/terminal.h"
#include "terminal/terminal_screen.h"
#include "ui/icons.h"
#include "ui/widgets.h"
#include <algorithm>
#include <cmath>
#include <format>
#include <imgui_internal.h>
#include <list>
#include <optional>
#include <windows.h>

namespace next {
namespace {

namespace fs = std::filesystem;

constexpr float kListWidth = 160;
/// Height of a row compared with the letter, as in the terminal of VS Code.
constexpr float kRowOfLetter = 1.2f;
constexpr double kSizeSettles = 0.12;
constexpr int kWheelRows = 3;
constexpr int kSmallestColumns = 20;
constexpr int kSmallestRows = 2;
/// Lines of a shell that come back with the session.
constexpr size_t kKeptLines = 300;
constexpr ImU32 kSelected = IM_COL32(38, 79, 120, 255);

/// A letter by the number of its row since the start, which stays the same when old rows are forgotten.
struct Place {
    size_t row = 0;
    int column = 0;
    auto operator<=>(const Place&) const = default;
};

struct Shell {
    Shell(int columns, int rows, size_t kept) : screen(columns, rows, kept), columns(columns), rows(rows) {}

    PseudoConsole console;
    TerminalScreen screen;
    std::string name;
    /// Why it ended or did not start. The shell stays, so that the person can read it.
    std::string problem;
    int columns;
    int rows;
    double sizeChanged = 0;
    int id = 0;
    /// The end of the text is on the screen, and stays there when more comes.
    bool followsEnd = true;
    std::optional<Place> from;
    Place to;
};

/// A program that a new terminal can run.
struct ShellKind {
    std::string name;
    fs::path program;
    std::vector<std::string> arguments;
};

struct Terminals {
    std::list<Shell> shells;
    /// Id of the shell on the screen, 0 for the output of a script.
    int shown = 0;
    int last = 0;
    int columns = 80;
    int rows = 24;
    /// Frame when a shell last had the keys.
    int keysFrame = -10;
    bool wantsFocus = false;
    /// Last frame in which the panel was on the screen.
    int drawnFrame = -10;
    /// What the menu of the new terminal offers, looked for when it opens.
    std::vector<ShellKind> kinds;
};

Terminals& All() {
    static Terminals terminals;
    return terminals;
}

Shell* Shown() {
    const auto found = std::ranges::find(All().shells, All().shown, &Shell::id);
    return found == All().shells.end() ? nullptr : &*found;
}

// ─── Shells ─────────────────────────────────────────────────────────────────

/// Looks for a program in the folders that Windows knows.
fs::path FindProgram(const wchar_t* name) {
    wchar_t found[MAX_PATH] = {};
    return SearchPathW(nullptr, name, nullptr, MAX_PATH, found, nullptr) ? found : L"";
}

/// A text of the registry, empty when it is not there.
std::wstring RegistryText(HKEY root, const std::wstring& key, const wchar_t* name) {
    wchar_t text[MAX_PATH] = {};
    DWORD size = sizeof text;
    return RegGetValueW(root, key.c_str(), name, RRF_RT_REG_SZ, nullptr, text, &size) == ERROR_SUCCESS ? text : L"";
}

fs::path FindGitBash() {
    for (const HKEY root : {HKEY_LOCAL_MACHINE, HKEY_CURRENT_USER}) {
        const fs::path folder = RegistryText(root, L"SOFTWARE\\GitForWindows", L"InstallPath");
        std::error_code problem;
        if (const fs::path bash = folder / "bin" / "bash.exe"; !folder.empty() && fs::exists(bash, problem)) return bash;
    }
    return {};
}

/// The distributions of WSL, from the registry because its own program can take seconds to answer.
std::vector<std::string> Distributions() {
    const std::wstring place = L"Software\\Microsoft\\Windows\\CurrentVersion\\Lxss";
    std::vector<std::string> names;
    HKEY list = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, place.c_str(), 0, KEY_READ, &list) != ERROR_SUCCESS) return names;
    wchar_t key[MAX_PATH] = {};
    for (DWORD i = 0, size = MAX_PATH; RegEnumKeyExW(list, i, key, &size, nullptr, nullptr, nullptr, nullptr) == ERROR_SUCCESS; ++i, size = MAX_PATH) {
        const std::string name = PathText(RegistryText(HKEY_CURRENT_USER, place + L"\\" + key, L"DistributionName"));
        if (!name.empty() && !name.starts_with("docker-desktop")) names.push_back(name); // those have no shell for a person
    }
    RegCloseKey(list);
    std::ranges::sort(names);
    return names;
}

/// What this computer has. The names are also the options of the setting "terminal.shell".
std::vector<ShellKind> FindShells() {
    std::vector<ShellKind> kinds;
    fs::path powershell = FindProgram(L"pwsh.exe");
    if (powershell.empty()) powershell = FindProgram(L"powershell.exe");
    if (!powershell.empty()) kinds.push_back({"PowerShell", powershell, {"-NoLogo"}});
    if (const fs::path prompt = FindProgram(L"cmd.exe"); !prompt.empty()) kinds.push_back({"Command Prompt", prompt, {}});
    if (const fs::path bash = FindGitBash(); !bash.empty()) kinds.push_back({"Git Bash", bash, {"--login", "-i"}});
    if (const fs::path linux = FindProgram(L"wsl.exe"); !linux.empty())
        for (const std::string& name : Distributions()) kinds.push_back({name + " (WSL)", linux, {"-d", name}});
    return kinds;
}

/// The one of the setting, or the first one when this computer does not have it.
ShellKind UsualShell() {
    const std::vector<ShellKind> kinds = FindShells();
    const std::string& wanted = GetSettings().Text("terminal.shell");
    const auto found = std::ranges::find_if(kinds, [&](const ShellKind& kind) { return kind.name == wanted || (wanted == "WSL" && kind.name.ends_with("(WSL)")); });
    return found != kinds.end() ? *found : kinds.empty() ? ShellKind{"Terminal", {}, {}} : kinds.front();
}

/// The open folder, or the one of the person.
fs::path StartFolder(const App& app) {
    std::error_code problem;
    if (app.HasFolder() && fs::is_directory(app.folder, problem)) return app.folder;
    const wchar_t* home = _wgetenv(L"USERPROFILE");
    return home ? fs::path(home) : fs::path();
}

/// `past` is what a shell of before left on the screen.
void Open(const App& app, const ShellKind& kind, const std::vector<std::string>& past = {}) {
    Terminals& all = All();
    Shell& shell = all.shells.emplace_back(all.columns, all.rows, static_cast<size_t>(GetSettings().Number("terminal.kept-lines")));
    shell.id = all.shown = ++all.last;
    all.wantsFocus = true;
    shell.name = kind.name;
    if (!past.empty()) {
        std::string text = "\x1b[2m";
        for (const std::string& line : past) text += line + "\r\n";
        // The new shell begins with an empty screen, so the lines go above it.
        shell.screen.Write(text + "\x1b[0m" + std::string(static_cast<size_t>(shell.rows), '\n') + "\x1b[H");
    }
    if (const std::string problem = shell.console.Start(kind.program, kind.arguments, StartFolder(app), shell.columns, shell.rows); !problem.empty()) shell.problem = "The terminal could not be started: " + problem;
}

void CloseShell(int id) {
    Terminals& all = All();
    const auto found = std::ranges::find(all.shells, id, &Shell::id);
    if (found == all.shells.end()) return;
    const auto next = all.shells.erase(found);
    if (TerminalHasKeys() && !all.shells.empty()) all.wantsFocus = true; // the person goes on typing in the one that stays
    if (all.shown == id) all.shown = all.shells.empty() ? 0 : next == all.shells.end() ? all.shells.back().id : next->id;
}

void ReadShells(App& app) {
    Terminals& all = All();
    std::vector<int> ended;
    for (Shell& shell : all.shells) {
        if (!shell.problem.empty()) continue;
        const bool isRunning = shell.console.IsRunning(); // asked before reading, so that the last lines are not lost
        const size_t forgotten = shell.screen.Forgotten();
        shell.screen.Write(shell.console.Read());
        shell.console.Write(shell.screen.TakeAnswers());
        if (shell.from && shell.from->row < shell.screen.Forgotten() && forgotten != shell.screen.Forgotten()) shell.from.reset();
        if (isRunning) continue;
        if (const unsigned long code = shell.console.ExitCode()) shell.problem = std::format("{} ended with code {}", shell.name, code);
        else ended.push_back(shell.id);
    }
    for (const int id : ended) CloseShell(id);
    if (!ended.empty() && all.shells.empty() && !HasScriptOutput() && app.panels.tab == BottomTab::Terminal) app.panels.bottom = false; // as VS Code does after "exit"
}

// ─── Keys ───────────────────────────────────────────────────────────────────

/// What a terminal sends for a key that is not a letter. @ref Dickey, Moy "XTerm Control Sequences", "PC-Style Function Keys"
std::string SequenceOf(ImGuiKey key, bool hasApplicationKeys) {
    const ImGuiIO& io = ImGui::GetIO();
    const int modifiers = 1 + (io.KeyShift ? 1 : 0) + (io.KeyAlt ? 2 : 0) + (io.KeyCtrl ? 4 : 0);
    const auto letter = [&](char end) { return modifiers > 1 ? std::format("\x1b[1;{}{}", modifiers, end) : std::format("\x1b{}{}", hasApplicationKeys ? 'O' : '[', end); };
    const auto number = [&](int code) { return modifiers > 1 ? std::format("\x1b[{};{}~", code, modifiers) : std::format("\x1b[{}~", code); };
    const auto function = [&](char end) { return modifiers > 1 ? std::format("\x1b[1;{}{}", modifiers, end) : std::format("\x1bO{}", end); };
    switch (key) {
    case ImGuiKey_UpArrow: return letter('A');
    case ImGuiKey_DownArrow: return letter('B');
    case ImGuiKey_RightArrow: return letter('C');
    case ImGuiKey_LeftArrow: return letter('D');
    case ImGuiKey_Home: return letter('H');
    case ImGuiKey_End: return letter('F');
    case ImGuiKey_Insert: return number(2);
    case ImGuiKey_Delete: return number(3);
    case ImGuiKey_PageUp: return number(5);
    case ImGuiKey_PageDown: return number(6);
    case ImGuiKey_F1: return function('P');
    case ImGuiKey_F2: return function('Q');
    case ImGuiKey_F3: return function('R');
    case ImGuiKey_F4: return function('S');
    case ImGuiKey_F7: return number(18);
    case ImGuiKey_F8: return number(19);
    case ImGuiKey_Enter: case ImGuiKey_KeypadEnter: return io.KeyAlt ? "\x1b\r" : "\r";
    case ImGuiKey_Escape: return "\x1b";
    case ImGuiKey_Tab: return io.KeyShift ? "\x1b[Z" : "\t";
    case ImGuiKey_Backspace: return io.KeyCtrl ? "\x17" : io.KeyAlt ? "\x1b\x7f" : "\x7f"; // with Ctrl a whole word goes
    default: return "";
    }
}

std::string SelectedText(const Shell& shell) {
    if (!shell.from) return "";
    const auto [first, last] = std::minmax(*shell.from, shell.to);
    std::string text;
    for (size_t row = first.row; row <= last.row && row >= shell.screen.Forgotten() && row - shell.screen.Forgotten() < shell.screen.Count(); ++row) {
        const TerminalRow& cells = shell.screen.Row(row - shell.screen.Forgotten());
        const int start = row == first.row ? first.column : 0, end = row == last.row ? last.column : static_cast<int>(cells.cells.size());
        std::string line;
        for (int column = start; column < std::min(end, static_cast<int>(cells.cells.size())); ++column) {
            const TerminalCell& cell = cells.cells[static_cast<size_t>(column)];
            if (cell.isContinued) continue;
            char letter[5] = {};
            ImTextCharToUtf8(letter, cell.letter);
            line += letter;
        }
        if (!cells.isWrapped || row == last.row) line.erase(line.find_last_not_of(' ') + 1);
        text += line;
        if (row != last.row && !cells.isWrapped) text += "\n";
    }
    return text;
}

bool Copy(Shell& shell) {
    const std::string text = SelectedText(shell);
    if (text.empty()) return false;
    ImGui::SetClipboardText(text.c_str());
    shell.from.reset();
    return true;
}

void Paste(Shell& shell) {
    const char* clipboard = ImGui::GetClipboardText();
    if (!clipboard) return;
    std::string text;
    for (const char* letter = clipboard; *letter; ++letter) {
        if (*letter == '\n' && (letter == clipboard || letter[-1] != '\r')) text += '\r';
        else if (*letter != '\n' && *letter != '\x1b') text += *letter; // an escape could end the marks of the paste
    }
    shell.console.Write(shell.screen.MarksPaste() ? "\x1b[200~" + text + "\x1b[201~" : text);
}

void TakeKeys(Shell& shell) {
    ImGuiIO& io = ImGui::GetIO();
    ImGui::GetCurrentContext()->WantTextInputNextFrame = 1; // plain letters are text here, not shortcuts
    ImGui::SetNextFrameWantCaptureKeyboard(true);
    All().keysFrame = ImGui::GetFrameCount();
    std::string sent;
    const bool isPlainCtrl = io.KeyCtrl && !io.KeyAlt && !io.KeySuper; // Ctrl and Alt together are AltGr, which makes letters
    const auto pressed = [](ImGuiKey key) { return ImGui::IsKeyPressed(key); };
    if (isPlainCtrl) {
        const bool copies = pressed(ImGuiKey_C) && (io.KeyShift || shell.from);
        if (copies) Copy(shell);
        else if (pressed(ImGuiKey_V)) Paste(shell);
        else
            for (int letter = 0; letter < 26 && !io.KeyShift; ++letter) {
                const auto key = static_cast<ImGuiKey>(ImGuiKey_A + letter);
                if (key != ImGuiKey_V && pressed(key) && !PassesTerminal("", ImGuiMod_Ctrl | key)) sent += static_cast<char>(letter + 1);
            }
    }
    for (int key = ImGuiKey_NamedKey_BEGIN; key < ImGuiKey_NamedKey_END; ++key)
        if (pressed(static_cast<ImGuiKey>(key)) && !(isPlainCtrl && key == ImGuiKey_Tab)) sent += SequenceOf(static_cast<ImGuiKey>(key), shell.screen.HasApplicationKeys());
    for (const ImWchar letter : io.InputQueueCharacters) {
        if (letter < 32 || letter == 127 || isPlainCtrl) continue;
        char text[5] = {};
        ImTextCharToUtf8(text, letter);
        sent += (io.KeyAlt && !io.KeyCtrl ? "\x1b" : "") + std::string(text);
    }
    io.InputQueueCharacters.resize(0);
    if (sent.empty()) return;
    shell.from.reset();
    shell.followsEnd = true;
    shell.console.Write(sent);
}

// ─── Mouse ──────────────────────────────────────────────────────────────────

/// Letters of a word, for a double click: a path stays whole.
bool IsOfWord(char32_t letter) { return letter > 32 && !std::u32string_view(U"()[]{}'\",;`|").contains(letter); }

void SelectWord(Shell& shell, Place at) {
    const std::vector<TerminalCell>& cells = shell.screen.Row(at.row - shell.screen.Forgotten()).cells;
    const int count = static_cast<int>(cells.size());
    int from = std::clamp(at.column, 0, count - 1), to = from;
    while (from > 0 && IsOfWord(cells[static_cast<size_t>(from - 1)].letter)) --from;
    while (to < count && IsOfWord(cells[static_cast<size_t>(to)].letter)) ++to;
    if (to > from) shell.from = Place{at.row, from}, shell.to = {at.row, to};
}

void TakeMouse(Shell& shell, ImVec2 origin, ImVec2 cell) {
    const ImGuiIO& io = ImGui::GetIO();
    const float row = std::clamp((io.MousePos.y - origin.y) / cell.y, 0.0f, static_cast<float>(shell.screen.Count() - 1));
    const Place at{shell.screen.Forgotten() + static_cast<size_t>(row), std::clamp(static_cast<int>(std::lround((io.MousePos.x - origin.x) / cell.x)), 0, shell.screen.Columns())};
    static std::optional<Place> pressed;
    const bool isHovered = ImGui::IsWindowHovered();
    if (isHovered) ImGui::SetMouseCursor(ImGuiMouseCursor_TextInput);
    if (isHovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        shell.from.reset();
        pressed = at;
        if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) SelectWord(shell, {at.row, static_cast<int>((io.MousePos.x - origin.x) / cell.x)}), pressed.reset();
    }
    if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) pressed.reset();
    if (pressed && (at != *pressed || shell.from)) {
        shell.from = *pressed, shell.to = at;
        if (io.MousePos.y < ImGui::GetWindowPos().y) ImGui::SetScrollY(ImGui::GetScrollY() - cell.y), shell.followsEnd = false;
        if (io.MousePos.y > ImGui::GetWindowPos().y + ImGui::GetWindowHeight()) ImGui::SetScrollY(ImGui::GetScrollY() + cell.y);
    }
    if (isHovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right) && !Copy(shell)) Paste(shell);
    if (!isHovered || io.MouseWheel == 0) return;
    if (shell.screen.IsFullScreen()) { // it has no past, so the wheel moves the text of the program
        for (int i = 0; i < kWheelRows; ++i) shell.console.Write(io.MouseWheel > 0 ? "\x1b[A" : "\x1b[B");
        return;
    }
    ImGui::SetScrollY(ImGui::GetScrollY() - std::round(io.MouseWheel) * kWheelRows * cell.y);
    shell.followsEnd = false;
}

// ─── Drawing ────────────────────────────────────────────────────────────────

/// Letters that Consolas has, all with the same width.
bool IsRegular(char32_t letter) { return letter < 0x250 || (letter >= 0x2500 && letter < 0x25A0); }

void DrawRow(const TerminalRow& row, ImVec2 from, ImVec2 cell) {
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const std::vector<TerminalCell>& cells = row.cells;
    for (size_t start = 0; start < cells.size();) {
        const TerminalCell& first = cells[start];
        size_t end = start + 1;
        while (end < cells.size() && cells[end].color == first.color && cells[end].back == first.back && cells[end].isUnderlined == first.isUnderlined) ++end;
        const float x0 = from.x + static_cast<float>(start) * cell.x, x1 = from.x + static_cast<float>(end) * cell.x;
        const ImU32 tint = first.color ? first.color : color::kText;
        if (first.back) draw->AddRectFilled({x0, from.y}, {x1, from.y + cell.y}, first.back);
        if (first.isUnderlined) draw->AddRectFilled({x0, from.y + cell.y - 2}, {x1, from.y + cell.y - 1}, tint);
        const float y = from.y + ImFloor((cell.y - ImGui::GetFontSize()) * 0.5f);
        std::string text;
        size_t textStart = start;
        const auto flush = [&] {
            if (text.find_first_not_of(' ') != std::string::npos) draw->AddText({from.x + static_cast<float>(textStart) * cell.x, y}, tint, text.c_str());
            text.clear();
        };
        for (size_t i = start; i < end; ++i) {
            if (cells[i].isContinued) continue;
            char letter[5] = {};
            ImTextCharToUtf8(letter, cells[i].letter);
            if (!IsRegular(cells[i].letter)) {
                flush();
                draw->AddText({from.x + static_cast<float>(i) * cell.x, y}, tint, letter);
                textStart = i + 1;
                continue;
            }
            if (text.empty()) textStart = i;
            text += letter;
        }
        flush();
        start = end;
    }
}

void DrawSelected(const Shell& shell, size_t index, ImVec2 from, ImVec2 cell) {
    if (!shell.from) return;
    const auto [first, last] = std::minmax(*shell.from, shell.to);
    const size_t row = shell.screen.Forgotten() + index;
    if (row < first.row || row > last.row) return;
    const int start = row == first.row ? first.column : 0, end = row == last.row ? last.column : shell.screen.Columns();
    ImGui::GetWindowDrawList()->AddRectFilled({from.x + static_cast<float>(start) * cell.x, from.y}, {from.x + static_cast<float>(end) * cell.x, from.y + cell.y}, kSelected);
}

void DrawCursor(const Shell& shell, ImVec2 origin, ImVec2 cell, bool hasKeys) {
    if (!shell.screen.ShowsCursor() || !shell.problem.empty()) return;
    const ImVec2 from(origin.x + static_cast<float>(shell.screen.CursorColumn()) * cell.x, origin.y + static_cast<float>(shell.screen.CursorRow()) * cell.y), to(from.x + cell.x, from.y + cell.y);
    ImDrawList* draw = ImGui::GetWindowDrawList();
    if (!hasKeys) return draw->AddRect(from, to, color::kMuted);
    draw->AddRectFilled(from, to, color::kText);
    TerminalRow under{{shell.screen.Row(shell.screen.CursorRow()).cells[static_cast<size_t>(shell.screen.CursorColumn())]}, false};
    under.cells[0].color = color::kBackground, under.cells[0].back = 0;
    DrawRow(under, from, cell);
}

/// Tells the shell its size, once the person lets go of the edge of the panel.
void FollowSize(Shell& shell, int columns, int rows) {
    Terminals& all = All();
    const double now = ImGui::GetTime();
    if (columns != all.columns || rows != all.rows) all.columns = columns, all.rows = rows, shell.sizeChanged = now;
    if ((shell.columns == columns && shell.rows == rows) || now - shell.sizeChanged < kSizeSettles) return;
    shell.columns = columns, shell.rows = rows;
    shell.screen.Resize(columns, rows);
    shell.console.Resize(columns, rows);
}

void DrawShellText(Shell& shell, float width) {
    if (std::exchange(All().wantsFocus, false) || ImGui::IsWindowFocused()) ImGui::SetNextWindowFocus();
    ImGui::PushStyleColor(ImGuiCol_ChildBg, IM_COL32_BLACK_TRANS);
    ImGui::BeginChild("##shell", {width, 0}, 0, ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoScrollWithMouse);
    const float size = GetSettings().Number("terminal.text-size");
    PushText(GetFonts().mono, size / ImGui::GetStyle().FontScaleMain); // its own size, whatever the size of the rest
    const ImVec2 cell(ImGui::CalcTextSize("MMMMMMMMMM").x / 10, ImFloor(Px(size * kRowOfLetter)));
    const ImVec2 area(width - ImGui::GetStyle().ScrollbarSize, ImGui::GetWindowHeight()); // the bar has its place before there is one
    FollowSize(shell, std::max(kSmallestColumns, static_cast<int>(area.x / cell.x)), std::max(kSmallestRows, static_cast<int>(area.y / cell.y)));

    const bool hasKeys = ImGui::IsWindowFocused() && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel);
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const float height = static_cast<float>(shell.screen.Count()) * cell.y;
    TakeMouse(shell, origin, cell);
    if (hasKeys && shell.problem.empty()) TakeKeys(shell);
    const auto firstRow = static_cast<size_t>(std::max(0.0f, ImGui::GetScrollY() / cell.y));
    const size_t lastRow = std::min(shell.screen.Count(), firstRow + static_cast<size_t>(area.y / cell.y) + 2);
    for (size_t i = firstRow; i < lastRow; ++i) {
        const ImVec2 from(origin.x, origin.y + static_cast<float>(i) * cell.y);
        DrawSelected(shell, i, from, cell);
        DrawRow(shell.screen.Row(i), from, cell);
    }
    DrawCursor(shell, origin, cell, hasKeys);
    ImGui::Dummy({area.x, std::max(height, area.y)});
    ImGui::PopFont();
    if (!shell.problem.empty()) Tinted(shell.problem.c_str(), color::kRed);
    if (shell.followsEnd) ImGui::SetScrollY(ImGui::GetScrollMaxY() + cell.y);
    else if (ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 1 && ImGui::GetIO().MouseWheel == 0) shell.followsEnd = true;
    ImGui::EndChild();
    ImGui::PopStyleColor();
}

/// New and close, and the list when there is more than one to choose.
void DrawList(App& app, bool hasList) {
    Terminals& all = All();
    ImGui::BeginChild("##shells", {0, 0});
    if (IconButton("new", icon::kPlus, "New Terminal")) Open(app, UsualShell());
    if (hasList) ImGui::SameLine();
    if (IconButton("kinds", icon::kChevronDown, "Launch Profile...")) all.kinds = FindShells(), ImGui::OpenPopup("##kinds");
    if (BeginMenuPopup("##kinds")) {
        for (const ShellKind& kind : all.kinds)
            if (MenuEntry(kind.name.c_str(), icon::kSquareTerminal)) Open(app, kind);
        ImGui::EndPopup();
    }
    if (hasList) ImGui::SameLine();
    if (IconButton("end", icon::kTrash2, "Kill Terminal", false, all.shown != 0)) CloseShell(all.shown);
    if (hasList && HasScriptOutput() && ImGui::Selectable(Labeled(icon::kPlay, ScriptName()).c_str(), all.shown == 0)) all.shown = 0;
    for (const Shell& shell : all.shells) {
        if (!hasList) break;
        ImGui::PushID(shell.id);
        if (ImGui::Selectable(Labeled(icon::kSquareTerminal, shell.name).c_str(), all.shown == shell.id)) all.shown = shell.id, all.wantsFocus = true;
        ImGui::PopID();
    }
    ImGui::EndChild();
}

} // namespace

bool TerminalHasKeys() { return ImGui::GetFrameCount() - All().keysFrame <= 1; }

bool PassesTerminal(std::string_view command, int keys) {
    if (command.starts_with("panel.") || command.starts_with("view.")) return true;
    if (command.starts_with("markdown.")) return false; // Ctrl+Shift+V pastes in a shell
    const int key = keys & ~ImGuiMod_Mask_;
    if ((key >= ImGuiKey_F5 && key <= ImGuiKey_F12 && key != ImGuiKey_F7 && key != ImGuiKey_F8) || ((keys & ImGuiMod_Ctrl) && (keys & (ImGuiMod_Shift | ImGuiMod_Alt)))) return true;
    return keys == (ImGuiMod_Ctrl | ImGuiKey_P) || keys == (ImGuiMod_Ctrl | ImGuiKey_J) || keys == (ImGuiMod_Ctrl | ImGuiKey_B);
}

void ShowScriptOutput() { All().shown = 0; }

Json KeepTerminals() {
    Json list = Json::array();
    size_t shown = 0;
    for (const Shell& shell : All().shells) {
        if (!shell.problem.empty()) continue;
        if (shell.id == All().shown) shown = list.size();
        Json lines = Json::array();
        size_t end = shell.screen.IsFullScreen() ? 0 : shell.screen.Count(); // a program had the whole screen, and it is gone
        while (end && shell.screen.TextOf(end - 1).empty()) --end;
        for (size_t i = end > kKeptLines ? end - kKeptLines : 0; i < end; ++i) lines.push_back(shell.screen.TextOf(i));
        list.push_back({{"shell", shell.name}, {"lines", std::move(lines)}});
    }
    return {{"list", std::move(list)}, {"shown", shown}};
}

void RestoreTerminals(App& app, const Json& kept) {
    const std::vector<ShellKind> kinds = FindShells();
    std::vector<int> opened;
    for (const Json& each : kept.at("list")) {
        const auto kind = std::ranges::find(kinds, each.at("shell").get<std::string>(), &ShellKind::name);
        Open(app, kind != kinds.end() ? *kind : UsualShell(), each.at("lines").get<std::vector<std::string>>());
        opened.push_back(All().shown);
    }
    if (const size_t shown = kept.at("shown").get<size_t>(); shown < opened.size()) All().shown = opened[shown];
    All().wantsFocus = false;
}

std::string ShellState() {
    const Shell* shell = Shown();
    std::string text;
    for (size_t i = 0; shell && i < shell->screen.Count(); ++i) text += shell->screen.TextOf(i) + "\n";
    text.erase(text.find_last_not_of('\n') + 1);
    return std::format("\"shells\":{},\"shellHasKeys\":{},\"shell\":{}", All().shells.size(), TerminalHasKeys(), Quoted(text));
}

void ReadTerminals(App& app) {
    ReadShells(app);
    ReadScriptOutput(app);
}

void DrawTerminal(App& app) {
    ReadTerminals(app);
    Terminals& all = All();
    constexpr int kFirstFrames = 2;
    const int frame = ImGui::GetFrameCount();
    const bool isOpened = std::exchange(all.drawnFrame, frame) + 1 < frame;
    if (all.shells.empty() && !HasScriptOutput()) Open(app, UsualShell());
    if (isOpened) all.wantsFocus = frame > kFirstFrames; // a panel that was open when the editor closed leaves the keys to the document
    if (!Shown() && !HasScriptOutput() && !all.shells.empty()) all.shown = all.shells.front().id;
    const bool hasList = all.shells.size() + (HasScriptOutput() ? 1 : 0) > 1;
    const float width = std::max(1.0f, ImGui::GetContentRegionAvail().x - Px(hasList ? kListWidth : metric::kAction) - ImGui::GetStyle().ItemSpacing.x);
    if (Shell* shell = Shown()) DrawShellText(*shell, width);
    else all.wantsFocus = false, DrawScriptOutput(app, width);
    ImGui::SameLine();
    DrawList(app, hasList);
}

} // namespace next
