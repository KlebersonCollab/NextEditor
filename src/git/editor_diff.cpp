#include "git/editor_diff.h"
#include "app/app.h"
#include "git/git.h"
#include "platform/files.h"
#include "settings/settings.h"
#include "ui/icons.h"
#include "ui/widgets.h"
#include <algorithm>
#include <format>
#include <imgui_internal.h>

namespace next {
namespace {

constexpr ImU32 kAddedBg = IM_COL32(70, 149, 74, 55);
constexpr ImU32 kRemovedBg = IM_COL32(200, 72, 66, 55);
constexpr ImU32 kFillerBg = IM_COL32(128, 128, 128, 20);
constexpr ImU32 kFillerHatch = IM_COL32(128, 128, 128, 45);
constexpr ImU32 kAddedText = IM_COL32(115, 201, 145, 255);
constexpr ImU32 kRemovedText = IM_COL32(241, 118, 118, 255);

struct SideRow {
    const DiffLine* left = nullptr;
    const DiffLine* right = nullptr;
};

/// Pairs consecutive Removed + Added runs into aligned side-by-side rows.
std::vector<SideRow> BuildSideRows(const std::vector<DiffLine>& lines) {
    std::vector<SideRow> rows;
    size_t i = 0;
    while (i < lines.size()) {
        if (lines[i].kind == DiffLine::Kind::Same) {
            rows.push_back({&lines[i], &lines[i]});
            ++i;
            continue;
        }
        std::vector<const DiffLine*> removed;
        std::vector<const DiffLine*> added;
        while (i < lines.size() && lines[i].kind != DiffLine::Kind::Same) {
            if (lines[i].kind == DiffLine::Kind::Removed) removed.push_back(&lines[i]);
            else if (lines[i].kind == DiffLine::Kind::Added) added.push_back(&lines[i]);
            ++i;
        }
        const size_t count = std::max(removed.size(), added.size());
        for (size_t k = 0; k < count; ++k) {
            rows.push_back({k < removed.size() ? removed[k] : nullptr, k < added.size() ? added[k] : nullptr});
        }
    }
    return rows;
}

void DrawHatchedFiller(ImDrawList* draw, ImVec2 from, ImVec2 to) {
    draw->AddRectFilled(from, to, kFillerBg);
    draw->PushClipRect(from, to, true);
    const float step = Px(10);
    const float height = to.y - from.y;
    for (float x = from.x - height; x < to.x; x += step) {
        draw->AddLine({x, to.y}, {x + height, from.y}, kFillerHatch, 1.0f);
    }
    draw->PopClipRect();
}

void DrawPaneCell(ImDrawList* draw, const DiffLine* item, bool isLeft, ImVec2 from, float width, float lineHeight, float gutterWidth, float scrollX) {
    const ImVec2 to(from.x + width, from.y + lineHeight);
    if (!item) {
        DrawHatchedFiller(draw, from, to);
        return;
    }
    const bool isChange = item->kind != DiffLine::Kind::Same;
    if (item->kind == DiffLine::Kind::Added) draw->AddRectFilled(from, to, kAddedBg);
    else if (item->kind == DiffLine::Kind::Removed) draw->AddRectFilled(from, to, kRemovedBg);

    const int lineNum = isLeft ? item->before : item->after;
    const std::string numText = lineNum > 0 ? std::to_string(lineNum) : "";
    const float textY = from.y + (lineHeight - ImGui::GetFontSize()) * 0.5f;
    if (!numText.empty()) {
        draw->AddText({from.x + Px(8), textY}, isChange ? (item->kind == DiffLine::Kind::Added ? kAddedText : kRemovedText) : color::kFaint, numText.c_str());
    }
    if (isChange) {
        const char* sign = item->kind == DiffLine::Kind::Added ? "+" : "-";
        draw->AddText({from.x + gutterWidth - Px(14), textY}, item->kind == DiffLine::Kind::Added ? kAddedText : kRemovedText, sign);
    }
    draw->PushClipRect({from.x + gutterWidth, from.y}, to, true);
    draw->AddText({from.x + gutterWidth + Px(6) - scrollX, textY}, color::kText, item->text.c_str());
    draw->PopClipRect();
}

} // namespace

DiffEditor::DiffEditor(App& app, std::string path, bool isStaged, std::string commitHash)
    : m_path(std::move(path)), m_isStaged(isStaged), m_commitHash(std::move(commitHash)) {
    Reload(app);
}

void DiffEditor::Reload(App& app) {
    if (m_loading.IsWorking()) return;
    const std::filesystem::path root = app.git.State().root;
    const std::filesystem::path absPath = app.Resolve(m_path);
    const std::string rel = app.git.IsRepository() ? app.git.RelativePath(absPath) : std::string();
    const bool isStaged = m_isStaged;
    const std::string commitHash = m_commitHash;
    m_loading.Start([root, absPath, rel, isStaged, commitHash]() -> LoadedDiff {
        LoadedDiff out;
        std::string leftText;
        std::string rightText;
        if (!commitHash.empty()) {
            out.leftLabel = commitHash + "^";
            out.rightLabel = commitHash;
            if (!rel.empty()) {
                if (auto before = Git::ShowFile(root, commitHash + "^:" + rel)) leftText = std::move(*before);
                if (auto after = Git::ShowFile(root, commitHash + ":" + rel)) rightText = std::move(*after);
            }
        } else if (isStaged) {
            out.leftLabel = "HEAD";
            out.rightLabel = "Index (Staged)";
            if (!rel.empty()) {
                if (auto head = Git::ShowFile(root, "HEAD:" + rel)) leftText = std::move(*head);
                if (auto idx = Git::ShowFile(root, ":" + rel)) rightText = std::move(*idx);
            }
        } else {
            out.leftLabel = "Index / HEAD";
            out.rightLabel = "Working Tree";
            if (!rel.empty()) {
                if (auto idx = Git::ShowFile(root, ":" + rel)) leftText = std::move(*idx);
                else if (auto head = Git::ShowFile(root, "HEAD:" + rel)) leftText = std::move(*head);
            }
            rightText = ReadFile(absPath);
        }
        out.lines = DiffOf(leftText, rightText);
        if (!rel.empty()) out.history = Git::History(root, rel, 20);
        out.added = CountOf(out.lines, DiffLine::Kind::Added);
        out.removed = CountOf(out.lines, DiffLine::Kind::Removed);
        return out;
    });
}

void DiffEditor::BeginFrame(App& app, float) {
    if (std::optional<LoadedDiff> done = m_loading.Take()) {
        m_loaded = std::move(*done);
        m_hasLoaded = true;
    }
    const int changesCount = static_cast<int>(app.git.State().changes.size());
    if (m_seenChangesRevision >= 0 && m_seenChangesRevision != changesCount) Reload(app);
    m_seenChangesRevision = changesCount;
}

std::string DiffEditor::Status() const {
    const std::string mode = !m_commitHash.empty() ? "Commit " + m_commitHash : (m_isStaged ? "Staged Diff" : "Working Tree Diff");
    return std::format("{}    +{}  -{}    {}", mode, m_loaded.added, m_loaded.removed, m_isSideBySide ? "Side by Side" : "Inline");
}

std::string DiffEditor::State() const {
    return std::format("\"diffPath\":{},\"diffStaged\":{},\"diffSideBySide\":{},\"diffAdded\":{},\"diffRemoved\":{}",
                       Quoted(m_path), m_isStaged ? "true" : "false", m_isSideBySide ? "true" : "false", m_loaded.added, m_loaded.removed);
}

void DiffEditor::DrawHeader(App& app) {
    const float height = Px(32);
    const ImVec2 from = ImGui::GetCursorScreenPos();
    const float width = ImGui::GetContentRegionAvail().x;
    ImDrawList* draw = ImGui::GetWindowDrawList();
    draw->AddRectFilled(from, {from.x + width, from.y + height}, color::kSurface);
    draw->AddLine({from.x, from.y + height}, {from.x + width, from.y + height}, color::kEdge);

    ImGui::SetCursorScreenPos({from.x + Px(metric::kWideMargin), from.y + Px(4)});
    PushText(GetFonts().bold, metric::kSmallText);
    Tinted(m_path.c_str(), color::kText);
    ImGui::PopFont();
    ImGui::SameLine(0, Px(12));
    PushText(nullptr, metric::kSmallText);
    Tinted(std::format("+{}", m_loaded.added).c_str(), kAddedText);
    ImGui::SameLine(0, Px(6));
    Tinted(std::format("-{}", m_loaded.removed).c_str(), kRemovedText);
    ImGui::PopFont();

    const float buttonWidth = Px(310);
    ImGui::SetCursorScreenPos({from.x + width - buttonWidth - Px(metric::kMargin), from.y + Px(3)});
    if (TextButton(icon::kHistory, m_showHistory ? "Diff" : "History")) m_showHistory = !m_showHistory;
    ImGui::SameLine(0, Px(6));
    if (TextButton(icon::kPanelLeft, m_isSideBySide ? "Inline" : "Side by Side")) m_isSideBySide = !m_isSideBySide, m_showHistory = false;
    ImGui::SameLine(0, Px(6));
    if (TextButton(icon::kFileCode, "Open File")) app.OpenText(m_path);

    ImGui::SetCursorScreenPos({from.x, from.y + height});
}

void DiffEditor::DrawSideBySide() {
    const std::vector<SideRow> rows = BuildSideRows(m_loaded.lines);
    const ImVec2 area = ImGui::GetContentRegionAvail();
    if (area.x < 1 || area.y < 1) return;

    const float half = std::floor((area.x - Px(1)) * 0.5f);
    const float labelHeight = Px(22);
    const ImVec2 top = ImGui::GetCursorScreenPos();
    ImDrawList* draw = ImGui::GetWindowDrawList();
    draw->AddRectFilled(top, {top.x + area.x, top.y + labelHeight}, color::kBackground);
    draw->AddLine({top.x + half, top.y}, {top.x + half, top.y + labelHeight}, color::kEdge);
    draw->AddLine({top.x, top.y + labelHeight}, {top.x + area.x, top.y + labelHeight}, color::kEdge);
    PushText(nullptr, metric::kTinyText);
    draw->AddText({top.x + Px(metric::kWideMargin), top.y + Px(4)}, color::kMuted, m_loaded.leftLabel.c_str());
    draw->AddText({top.x + half + Px(metric::kWideMargin), top.y + Px(4)}, color::kMuted, m_loaded.rightLabel.c_str());
    ImGui::PopFont();
    ImGui::SetCursorScreenPos({top.x, top.y + labelHeight});

    ImGui::PushStyleColor(ImGuiCol_ChildBg, color::kBackground);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::BeginChild("##diff-sbs", {area.x, area.y - labelHeight}, 0, ImGuiWindowFlags_AlwaysVerticalScrollbar | ImGuiWindowFlags_HorizontalScrollbar);
    PushText(GetFonts().mono, GetSettings().Number("code.text-size") / ImGui::GetStyle().FontScaleMain);
    const float lineHeight = ImGui::GetTextLineHeight() + Px(4);
    const float gutterWidth = Px(56);
    const float scrollX = ImGui::GetScrollX();
    ImDrawList* bodyDraw = ImGui::GetWindowDrawList();

    ImGuiListClipper clipper;
    clipper.Begin(static_cast<int>(rows.size()), lineHeight);
    while (clipper.Step()) {
        for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i) {
            const SideRow& row = rows[static_cast<size_t>(i)];
            const ImVec2 rowPos = ImGui::GetCursorScreenPos();
            DrawPaneCell(bodyDraw, row.left, true, rowPos, half, lineHeight, gutterWidth, scrollX);
            bodyDraw->AddLine({rowPos.x + half, rowPos.y}, {rowPos.x + half, rowPos.y + lineHeight}, color::kEdge);
            DrawPaneCell(bodyDraw, row.right, false, {rowPos.x + half + Px(1), rowPos.y}, area.x - half - Px(1), lineHeight, gutterWidth, scrollX);
            ImGui::Dummy({area.x, lineHeight});
        }
    }
    ImGui::PopFont();
    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
}

void DiffEditor::DrawInline() {
    const ImVec2 area = ImGui::GetContentRegionAvail();
    if (area.x < 1 || area.y < 1) return;
    ImGui::PushStyleColor(ImGuiCol_ChildBg, color::kBackground);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::BeginChild("##diff-inline", area, 0, ImGuiWindowFlags_AlwaysVerticalScrollbar | ImGuiWindowFlags_HorizontalScrollbar);
    PushText(GetFonts().mono, GetSettings().Number("code.text-size") / ImGui::GetStyle().FontScaleMain);
    const float lineHeight = ImGui::GetTextLineHeight() + Px(4);
    const float gutterWidth = Px(56);
    const float scrollX = ImGui::GetScrollX();
    ImDrawList* bodyDraw = ImGui::GetWindowDrawList();

    ImGuiListClipper clipper;
    clipper.Begin(static_cast<int>(m_loaded.lines.size()), lineHeight);
    while (clipper.Step()) {
        for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i) {
            const DiffLine& item = m_loaded.lines[static_cast<size_t>(i)];
            const ImVec2 rowPos = ImGui::GetCursorScreenPos();
            DrawPaneCell(bodyDraw, &item, item.kind == DiffLine::Kind::Removed, rowPos, area.x, lineHeight, gutterWidth, scrollX);
            ImGui::Dummy({area.x, lineHeight});
        }
    }
    ImGui::PopFont();
    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
}

void DiffEditor::DrawFileHistory() {
    if (m_loaded.history.empty()) return EmptyState(icon::kHistory, "No commit history", m_path.c_str());
    const ImVec2 area = ImGui::GetContentRegionAvail();
    if (area.x < 1 || area.y < 1) return;
    ImGui::BeginChild("##diff-history", area);
    for (const GitCommit& commit : m_loaded.history) {
        ImGui::PushID(commit.hash.c_str());
        const float height = Px(metric::kRow);
        const ImVec2 from = ImGui::GetCursorScreenPos();
        ImGui::Dummy({area.x, height});
        ImDrawList* draw = ImGui::GetWindowDrawList();
        const float y = from.y + (height - ImGui::GetFontSize()) * 0.5f;
        draw->AddText({from.x + Px(metric::kWideMargin), y}, color::kFaint, commit.hash.c_str());
        draw->AddText({from.x + Px(88), y}, color::kText, commit.subject.c_str());
        const std::string meta = std::format("{} · {}", commit.author, commit.when);
        const float metaW = ImGui::CalcTextSize(meta.c_str()).x;
        draw->AddText({from.x + area.x - metaW - Px(metric::kWideMargin), y}, color::kMuted, meta.c_str());
        ImGui::PopID();
    }
    ImGui::EndChild();
}

void DiffEditor::Draw(App& app) {
    ImGui::PushID(m_path.c_str());
    DrawHeader(app);
    if (!m_hasLoaded) {
        EmptyState(icon::kGitBranch, "Loading diff...", "");
    } else if (m_showHistory) {
        DrawFileHistory();
    } else if (m_loaded.lines.empty() || (m_loaded.added == 0 && m_loaded.removed == 0)) {
        EmptyState(icon::kCheck, "No differences", m_path.c_str());
    } else if (m_isSideBySide) {
        DrawSideBySide();
    } else {
        DrawInline();
    }
    ImGui::PopID();
}

} // namespace next
