#include "platform/disk_text.h"
#include "platform/files.h"

namespace next {
namespace {

constexpr double kLookEvery = 1;

std::string WithReturns(const std::string& text) {
    std::string result;
    for (const char letter : text) {
        if (letter == '\n') result += '\r';
        result += letter;
    }
    return result;
}

} // namespace

void DiskText::Open(std::filesystem::path file, bool isText) {
    m_file = std::move(file);
    m_isText = isText;
    std::error_code missing;
    m_time = std::filesystem::last_write_time(m_file, missing);
    m_text = ReadFile(m_file);
    m_isWarned = false;
}

bool DiskText::HasChanged(double now) {
    if (now < m_nextLook) return false;
    m_nextLook = now + kLookEvery;
    std::error_code missing;
    const auto time = std::filesystem::last_write_time(m_file, missing);
    if (missing || time == m_time) return false;
    m_time = time;
    return ReadFile(m_file) != m_text; // written again with the same text is no change
}

bool DiskText::IsAsRead() const {
    std::error_code missing;
    return std::filesystem::exists(m_file, missing) && ReadFile(m_file) == m_text;
}

std::string DiskText::Write(std::string text) {
    std::error_code missing;
    if (std::filesystem::exists(m_file, missing)) {
        const std::string there = ReadFile(m_file);
        const bool isOther = there != m_text;
        if (isOther && !(m_isWarned && there == m_other)) {
            m_isWarned = true;
            m_other = there;
            return "another program changed it since it was opened. Save again to replace that version";
        }
    }
    if (m_isText && m_text.contains("\r\n")) text = WithReturns(text);
    if (const std::string problem = WriteWhole(m_file, text); !problem.empty()) return problem;
    m_text = std::move(text);
    m_time = std::filesystem::last_write_time(m_file, missing);
    m_isWarned = false;
    return "";
}

} // namespace next
