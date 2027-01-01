#pragma once
#include "platform/secret_text.h"
#include "remote/operations.h"
#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <string_view>

namespace next::team {

/// How far this computer came. The file has these words: "making", "entering", "knocking" and "member".
enum class Stage { Making, Entering, Knocking, Member };

/// What has to be there after a start. Nothing of it is a secret.
struct Kept {
    Stage stage = Stage::Making;
    /// As the person wrote it: the name of the server, without a scheme and without a port.
    std::string server = {};
    std::string relay = {};
    /// 64 letters of hex, empty until the door or the code said it.
    std::string network = {};
    int port = 0;
    /// Where each PC was reached the last time, by its id.
    std::map<std::string, std::string> addresses = {};
    /// When each one was last connected, in seconds since 1970.
    std::map<std::string, int64_t> seen = {};
    /// Of who knocked and waits for the yes.
    std::string knock = {}, number = {}, inviter = {};
    int64_t since = 0;
};

/// What only Windows opens, for this user.
struct Secrets {
    /// 64 letters of hex. Whoever has it is this computer for the team.
    Wiped key;
    /// Those of the code that is open, empty when there is none.
    Wiped letters;
    int64_t codeTime = 0;
    /// The PC that made the code.
    std::string codeBy;
};
/// How long a code counts at the door, in seconds.
inline constexpr int64_t kCodeCounts = 7 * 24 * 60 * 60;

/// Why this computer is in no network any more, for the page.
struct Note {
    std::string why, by;
    int64_t time = 0;
};

/// The files of a network, in host/team/. The folder is new/ until the list has this computer, and has the name of the network then.
/// Nothing is there without a network.
class Store {
public:
    enum class Found { Nothing, Whole, CutOff, Broken };

    void Open(std::filesystem::path folder);
    /// What the last life of the host left. CutOff is a network that was being made or a code that was being given: the password
    /// and the letters are not there any more, so the files are deleted. Broken has a key that does not open, and stays.
    Found Look();
    /// The folder of a new network, with a new key that is on the disk when this returns. What went wrong, empty when nothing did.
    std::string Begin(Kept first);
    std::string WriteKept();
    std::string WriteSecrets();
    /// The folder gets the name of the network. False when Windows does not do it now, and then it is for another try.
    bool Settle();
    bool IsSettled() const { return m_place != m_folder / kNew; }

    /// The folder of the network that is on the disk, found without its key. Empty when this computer is in none.
    std::filesystem::path Settled() const;
    /// The folder of the network. It has another name after Settle.
    const std::filesystem::path& Place() const { return m_place; }
    /// Every change of the list, the oldest first.
    const Json& Changes() const { return m_changes; }
    /// Writes them before anybody hears of them. A change with a number that is known takes the place of that one and of those after
    /// it. What went wrong, empty when nothing did.
    std::string AddChanges(const Json& changes);
    /// So that the whole list is asked for again.
    void DropChanges() { m_changes = Json::array(); }

    /// Deletes the network, the key first. What Windows does not delete now goes with TryAgain.
    void Forget();
    void TryAgain();

    const Note& LastNote() const { return m_note; }
    /// Without a `why` there is none any more.
    void SetNote(Note note);

    Kept kept;
    Secrets secrets;

private:
    static constexpr std::string_view kNew = "new";

    bool ReadSecrets();
    bool ReadKept();
    void ReadChanges();
    void Clear();

    std::filesystem::path m_folder, m_place;
    std::vector<std::filesystem::path> m_toDelete;
    Json m_changes = Json::array();
    Note m_note;
};

/// 64 letters of hex: a key, a PC or a network.
bool IsId(std::string_view text);
/// What can be the letters of a code. Only the door knows if they count.
bool IsLetters(std::string_view text);
/// Bytes from Windows that nobody can guess, as letters of hex.
bool AddRandomHex(size_t bytes, std::string& to);

} // namespace next::team
