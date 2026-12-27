#pragma once
#include "platform/later.h"
#include <filesystem>
#include <string>
#include <vector>

namespace next {

class App;

/// Every file of the open folder, for the palette and the search. Another thread reads it. What git ignores is left out,
/// and without git the folders that programs fill.
class FileList {
public:
    /// The paths from the folder, in order. Looks again when files changed or after a while, and gives the old ones until then.
    const std::vector<std::string>& Files(const App& app);
    bool IsReading() const { return m_reading.IsWorking(); }
    /// Changes when Files gives other files, or the same ones after one of them changed.
    int Version() const { return m_listed; }

private:
    std::vector<std::string> m_files;
    Later<std::vector<std::string>> m_reading;
    double m_nextRead = 0;
    /// Of the app, when the last reading began.
    int m_version = -1;
    /// The same, for the files that are listed now.
    int m_versionListed = -1;
    int m_listed = 0;
};

FileList& GetFileList();

} // namespace next
