#include "nexthost/team/team.h"
#include "platform/files.h"

/// What the page asks of the projects that the team shares.
namespace next::team {
namespace {

constexpr HostRoles kForWindows = static_cast<HostRoles>(HostRole::Window);

std::string TextOf(const HostCall& call, const char* name) { return call.Get<std::string>(name, ""); }

} // namespace

Json Team::ShareProject(const HostCall& call) {
    std::string id = TextOf(call, "id"), problem;
    if (id.empty() && !AddRandomHex(20, id)) throw std::runtime_error("Windows gave no number for this project"); // a folder without git
    std::optional<Shared> shared = ReadShared({{"id", id}, {"name", TextOf(call, "name")}, {"git", TextOf(call, "git")}, {"all", call.Get<std::string>("all", "changes")}, {"people", call.Get<Json>("people", Json::object())}, {"parts", call.Get<Json>("parts", Json::array())}}, problem);
    if (shared) problem = m_meeting.Share(std::move(*shared), PathFrom(TextOf(call, "folder")));
    if (!problem.empty()) throw std::runtime_error("The project is not shared: " + problem);
    return {{"id", id}};
}

std::vector<HostOperation> Team::ProjectOperations() {
    const auto checkMember = [this](const HostCall&) {
        CheckOrder();
        if (m_state != State::Member) throw std::runtime_error("This PC is in no network");
    };
    const auto checkShared = [this](const HostCall& call) {
        if (!m_meeting.Has(TextOf(call, "id"))) throw std::runtime_error("This project is not shared here");
    };
    // Each of `files` has the fields of its line in team.assets, as the page showed it: path, here, and the ids of the versions
    const auto deed = [&](const char* name, const char* help, Deed::Kind kind) {
        return Pressed(name, help, R"({"press": {"type": "string"}, "id": {"type": "string"}, "files": {"type": "array"}})", {"press", "id", "files"}, checkShared, [this, kind](HostBase& host, const HostCall& call) {
            std::vector<Deed> deeds;
            for (const Json& file : call.Get<Json>("files", Json::array())) deeds.push_back(ReadDeed(kind, file));
            Json changed;
            if (const std::string problem = m_meeting.Do(TextOf(call, "id"), std::move(deeds), changed); !problem.empty()) throw std::runtime_error(problem);
            host.Wake();
            return Json{{"changed", std::move(changed)}};
        });
    };
    return {
        deed("team.mine-counts", "Both changed these assets of a shared project, and the ones here are the newest now. Each of `files` is as its line showed it: `path`, `here` and the ids of its `versions`, with an empty one for a deletion. Answers with those that `changed` since then, each with its path and why; nothing is done to them.", Deed::Kind::kMineCounts),
        deed("team.keep", "Somebody deleted these assets, and the ones here are assets again for all. `files` and the answer are those of team.mine-counts.", Deed::Kind::kKeep),
        deed("team.delete", "Deletes these assets for all. Those that are here go to the Recycle Bin. `files` and the answer are those of team.mine-counts.", Deed::Kind::kDelete),
        deed("team.delete-too", "Somebody deleted these assets, and the ones here go to the Recycle Bin. `files` and the answer are those of team.mine-counts.", Deed::Kind::kDeleteToo),
        deed("team.take", "Both changed these assets: the version `take` of each comes in the place of the one here, which goes to the Recycle Bin. The rest of `files` and the answer are those of team.mine-counts.", Deed::Kind::kTake),
        deed("team.take-both", "Both changed these assets: the version `take` of each comes beside the one here, with the name of who made it, and the one here is the newest. The rest of `files` and the answer are those of team.mine-counts.", Deed::Kind::kTakeBoth),
        deed("team.rename-too", "Somebody renamed these assets, and the files here get their new names from the one in `from`. The rest of `files` and the answer are those of team.mine-counts.", Deed::Kind::kRenameToo),
        {"team.projects", "The projects that this PC shares with the team, and in `offered` those of others that have no folder here.", "{}", {}, RemoteEffect::Reads, kForWindows, [this](HostBase&, HostCall&) -> std::optional<Json> { return m_meeting.List(); }, true},
        {"team.assets", "500 assets of a shared project from the number `from` on, by their paths. The first call has no `list`, and the next ones have the number that it gave. `in` of the first call is the only asset of the list, or with a / at its end the folder that they are in.", R"({"id": {"type": "string"}, "list": {"type": "integer"}, "from": {"type": "integer"}, "in": {"type": "string"}})", {"id"}, RemoteEffect::Reads, kForWindows,
         [this, checkShared](HostBase&, HostCall& call) -> std::optional<Json> {
             checkShared(call);
             Json assets = m_meeting.Assets(TextOf(call, "id"), call.Get<long long>("list", 0), static_cast<size_t>(std::max(0ll, call.Get<long long>("from", 0))), TextOf(call, "in"));
             if (assets.is_null()) throw std::runtime_error("This list is not there any more. Ask for it from its start");
             return assets;
         }, true},
        Pressed("team.share", "Shares a folder of this PC with the team, or changes its name and rights. The id is the first commit of its git, and a new one without it. `all` and each of `people` is none, gets or changes. `parts` are the parts of the folder that are shared, each as a line of .gitignore, with a ! before what is left out: `*` is all, and without them the part for assets in .gitignore says it. An empty folder leaves it where it is.", R"({"press": {"type": "string"}, "folder": {"type": "string"}, "name": {"type": "string"}, "id": {"type": "string"}, "git": {"type": "string"}, "all": {"type": "string"}, "people": {"type": "object"}, "parts": {"type": "array"}})", {"press", "folder", "name"}, checkMember, [this](HostBase&, const HostCall& call) { return ShareProject(call); }),
        Pressed("team.have", "A project that somebody shares gets this folder here, which brings nothing yet. One without `parts` needs a clone. A folder that is not empty needs `withFiles`, as what is in it can go to the team. `parts` are those that the person saw: with other ones by now nothing is done.", R"({"press": {"type": "string"}, "id": {"type": "string"}, "folder": {"type": "string"}, "parts": {"type": "array"}, "withFiles": {"type": "boolean"}})", {"press", "id", "folder"}, checkMember,
            [this](HostBase& host, const HostCall& call) {
                if (const std::string problem = m_meeting.TakeProject(TextOf(call, "id"), PathFrom(TextOf(call, "folder")), call.Get<bool>("withFiles", false), call.Get<Json>("parts", Json())); !problem.empty()) throw std::runtime_error("The project is not here: " + problem);
                host.Wake();
                return Json::object();
            }),
        Pressed("team.unshare", "This PC shares the project no more. The files stay where they are.", R"({"press": {"type": "string"}, "id": {"type": "string"}})", {"press", "id"}, checkShared,
            [this](HostBase&, const HostCall& call) {
                if (const std::string problem = m_meeting.Unshare(TextOf(call, "id")); !problem.empty()) throw std::runtime_error("The project is still shared: " + problem);
                return Json::object();
            }),
        Pressed("team.get", "Brings assets of a shared project from the other PCs into its folder: what is not here or behind. Each of `paths` is an asset, a folder with a / at its end, or empty for all.", R"({"press": {"type": "string"}, "id": {"type": "string"}, "paths": {"type": "array"}})", {"press", "id", "paths"}, checkShared,
            [this](HostBase& host, const HostCall& call) {
                if (const std::string problem = m_meeting.Want(TextOf(call, "id"), call.Get<std::vector<std::string>>("paths", {})); !problem.empty()) throw std::runtime_error(problem);
                host.Wake();
                return Json::object();
            }),
        Pressed("team.stop-get", "Stops what `team.get` began, with the same words.", R"({"press": {"type": "string"}, "id": {"type": "string"}, "paths": {"type": "array"}})", {"press", "id", "paths"}, checkShared,
            [this](HostBase&, const HostCall& call) {
                m_meeting.StopGet(TextOf(call, "id"), call.Get<std::vector<std::string>>("paths", {}));
                return Json::object();
            }),
        {"team.tell-files","Only for a check: what would have been seen in the folder of a shared project. `what` of each is seen, lost, deleted, took or newest. Without it a file that has no id was deleted. `at` is when, in seconds, and `isNew` that no file was there before.", R"({"id": {"type": "string"}, "files": {"type": "array"}})", {"id", "files"}, RemoteEffect::Changes, kForWindows,
         [this, checkShared](HostBase& host, HostCall& call) -> std::optional<Json> {
             if (!host.IsHidden()) throw std::runtime_error("This is only for a check");
             checkShared(call);
             std::vector<Meeting::Change> changes;
             using Kind = Meeting::Change::Kind;
             const std::map<std::string, Kind> kinds = {{"seen", Kind::kSeen}, {"lost", Kind::kLost}, {"deleted", Kind::kDeleted}, {"took", Kind::kTook}, {"newest", Kind::kNewest}};
             for (const Json& file : call.Get<Json>("files", Json::array())) {
                 const std::string fileId = file.value("id", "");
                 changes.push_back({.kind = kinds.at(file.value("what", fileId.empty() ? "deleted" : "seen")), .path = file.at("path"), .id = fileId, .size = file.value("size", uint64_t{0}), .time = file.value("time", int64_t{0}), .at = file.value("at", 0.0), .isNew = file.value("isNew", false)});
             }
             m_meeting.Changed(TextOf(call, "id"), std::move(changes));
             host.Wake();
             return Json::object();
         }, true},
    };
}

} // namespace next::team
