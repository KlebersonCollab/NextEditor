#pragma once
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace next::team {

/// Where the version that this PC made goes before another one takes its place. Gives what went wrong, empty when nothing did.
/// It gets a second name of the file, beside it: the first one stays at its place until the new file is there.
using ToBin = std::function<std::string(const std::filesystem::path& file)>;
/// The Recycle Bin of Windows, without a question. Where there is none, or the file is too large for it, Windows deletes this name
/// and it says so: only for a file that has another name or copy, as what Put gives.
std::string ToRecycleBin(const std::filesystem::path& file);

/// The place of one asset in the folder of the project, with the file that is there now.
///
/// From Hold on nobody can write into that file, so the id that is asked for meanwhile is still the one of what Put takes away.
/// All of it waits for the disk, and Programs and the bin for other programs: on a worker.
class Place {
public:
    enum class Is {
        kFree,
        kFile,
        /// A program has it and does not let go. Programs() says which.
        kOpen,
        /// Nothing may be put there, see Problem().
        kRefused,
    };

    /// `path` is that of a record, which has the rules of ReadRecord behind it.
    Place(std::filesystem::path folder, const std::string& path);
    ~Place();
    Place(const Place&) = delete;
    Place& operator=(const Place&) = delete;

    /// Looks at what is there and holds it. Can be called again, also after Put or when it was open.
    Is Hold();
    void Let();
    /// Puts this whole file there with one rename, and lets go. What is there goes to the bin first when one is given, or is gone.
    /// Only after Hold, and when somebody put another file there since, it does nothing and says so.
    std::string Put(const std::filesystem::path& file, const ToBin& toBin);
    /// What is there goes to the bin, and nothing comes. As Put, only for a file that is held and still there.
    std::string Remove(const ToBin& toBin);
    /// The file that is held still has this name: many programs save by a rename over it.
    bool IsStillThere() const;

    const std::filesystem::path& File() const { return m_file; }
    const std::string& Problem() const { return m_problem; }
    /// The names of the programs that have the file open, such as "blender.exe". Empty when Windows does not know.
    std::string Programs() const;

private:
    struct Handles;
    /// Each folder on the way is a true one and stays where it is, as its handle is kept. Those that are missing are made when asked for.
    bool HoldFolders(bool makes);
    std::string GiveToBin(const ToBin& toBin) const;
    std::string Delete();
    std::string Rename(const std::filesystem::path& file, void* finished);
    bool Refuse(Is is, std::string problem);

    std::filesystem::path m_folder, m_file;
    std::vector<std::wstring> m_names; // of the folders on the way, and last of the file
    std::string m_problem;
    std::unique_ptr<Handles> m_handles;
    Is m_is = Is::kRefused;
};

} // namespace next::team
