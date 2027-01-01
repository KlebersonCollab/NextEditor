#pragma once
#include <cstdint>
#include <filesystem>
#include <optional>
#include <set>
#include <string>
#include <vector>

/// Where the two parts of the host meet that lending needs: the one with the script and the one with the network. Both run on one thread.
namespace next::lend {

/// What the script of this PC can for somebody of the team.
struct Able {
    /// How many pictures it takes, 0 for words.
    std::vector<size_t> takes;
    /// Minutes that one run can take.
    double most = 0;
};

/// A run for somebody of the team. What it says can go to the PC of that person, so it has no path and nothing that the script said.
struct LentRun {
    enum class State {
        /// It never came on the card.
        None,
        Runs,
        Made,
        Failed,
    };
    struct File {
        std::filesystem::path path;
        /// Such as ".glb".
        std::string end;
        uint64_t size = 0;
    };
    State state = State::None;
    /// On the card until now, or until its end. All that it could take when its end is not known.
    double minutes = 0;
    /// The word of Uses::Line.
    std::string end = {};
    std::string why = {};
    std::vector<File> files = {};
};

/// Makes the runs, each known by a number that is never given twice.
class Maker {
public:
    virtual ~Maker() = default;
    /// Nothing while there is no script.
    virtual std::optional<Able> AbleNow() const = 0;
    /// How many are on the card or go on it before any that is lent.
    virtual size_t Ahead() const = 0;
    /// Starts it now, for at most so many minutes. Gives why it did not, empty when it did.
    virtual std::string MakeLent(long long number, const std::vector<std::filesystem::path>& pictures, const std::string& words, double most) = 0;
    virtual LentRun LookAtLent(long long number) const = 0;
    /// The runs that are wanted. Each other one is ended and deleted. Before the first call all of them stay.
    virtual void KeepLent(std::set<long long> wanted) = 0;
};

/// Why nobody can be asked, when nobody lends. Who has no team reads this nowhere.
inline constexpr const char* kNobodyLends = "Nobody of the team lends their 3D script to you";

/// One picture that a model is made from.
struct Picture {
    /// Such as "image/png".
    std::string type;
    std::string bytes;
};

/// How something is that the team was asked for. All of its texts can go to a conversation, so what another PC said is cut and
/// cleaned before it comes here.
struct Asked {
    enum class State {
        /// Nobody knows it, or not any more.
        None,
        /// It waits, runs or comes.
        Works,
        Made,
        Failed,
    };
    State state = State::None;
    /// Such as "In the queue of STUDIO-02, 2 before it". Only for who looks, so it wakes nobody.
    std::string progress = {};
    /// The name of the PC that makes it, for a person.
    std::string pc = {};
    /// Why it failed, without a full stop.
    std::string why = {};
    /// When it is made: 1 or more, whole, looked at and inside of `folder`, where who takes them may write a file of its own.
    std::vector<LentRun::File> files = {};
    std::filesystem::path folder = {};
};

/// Asks the PCs of the team for runs of their scripts. Each has a name that who asks gives it, such as "j12-1", and is known by it
/// after the end of the host too. Nothing here waits, and LookAt is called each second for each one.
class Borrower {
public:
    virtual ~Borrower() = default;
    /// A PC that is on lends to this one. While not, WhyNotAsk is never empty.
    virtual bool IsLent() const = 0;
    /// Why no PC can make this now, such as that the limit is reached or that the one that lends is off. One sentence with the name of
    /// the PC and without a full stop, for the person and the conversation. kNobodyLends when there is nothing else to say.
    virtual std::string WhyNotAsk(size_t pictures, size_t largestPicture) const = 0;
    /// Keeps it on the disk and asks. Words or pictures, never both. Gives why it did not, empty when it did. A name that is known
    /// makes nothing new.
    virtual std::string Ask(const std::string& name, const std::vector<Picture>& pictures, const std::string& words) = 0;
    virtual Asked LookAt(const std::string& name) const = 0;
    /// Those that are wanted. Each other one is given up, and its files are deleted. Before the first call all of them stay.
    virtual void KeepAsked(std::set<std::string> wanted) = 0;
};

struct Desk {
    /// Null while the part with the script is not there.
    Maker* maker = nullptr;
    /// Null while the part with the network is not there.
    Borrower* borrower = nullptr;
};
inline Desk& TheDesk() {
    static Desk desk;
    return desk;
}

} // namespace next::lend
