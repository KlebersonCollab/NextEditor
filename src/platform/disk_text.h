#pragma once
#include <filesystem>
#include <string>

namespace next {

/// The text of a file as a document knows it. Notices when another program changes the file, so that neither version is
/// lost without a warning.
class DiskText {
public:
    /// Reads the file. One that does not exist yet has no text. The bytes of one that is not text are kept as they are.
    void Open(std::filesystem::path file, bool isText = true);
    /// As it is in the file, with its ends of line.
    const std::string& Text() const { return m_text; }

    /// Looks at the file about once per second. True once for each version that another program wrote.
    bool HasChanged(double now);
    /// Takes the version that is in the file now.
    void Read() { Open(m_file, m_isText); }
    /// The file is still the version that was read here.
    bool IsAsRead() const;
    /// Writes the text with the ends of line that the file had. When another program changed the file, the first call only
    /// says so and the second one replaces it. Returns why nothing was written, empty when it was.
    std::string Write(std::string text);

private:
    std::filesystem::path m_file;
    std::string m_text;
    std::filesystem::file_time_type m_time{};
    double m_nextLook = 0;
    /// Version of another program that the person was told about.
    std::string m_other;
    bool m_isWarned = false;
    bool m_isText = true;
};

} // namespace next
