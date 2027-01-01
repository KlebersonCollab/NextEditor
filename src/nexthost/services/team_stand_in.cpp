#include "nexthost/services/team_script.h"
#include "platform/files.h"
#include "platform/json_text.h"
#include <fstream>
#include <map>

namespace next::services {
namespace {

namespace fs = std::filesystem;

class StandIn : public lend::Borrower {
public:
    explicit StandIn(fs::path folder) : m_folder(std::move(folder)) {}

    bool IsLent() const override { return Read(m_folder / "lends.json").value("isLent", false); }
    std::string WhyNotAsk(size_t, size_t) const override { return Read(m_folder / "lends.json").value("why", IsLent() ? "" : lend::kNobodyLends); }
    std::string Ask(const std::string& name, const std::vector<lend::Picture>& pictures, const std::string& words) override {
        if (std::string why = WhyNotAsk(pictures.size(), 0); !why.empty()) return why;
        Json types = Json::array();
        for (const lend::Picture& picture : pictures) types.push_back({picture.type, picture.bytes.size()});
        fs::create_directories(m_folder / name);
        std::ofstream(m_folder / "asked.txt", std::ios::app) << Json{{"name", name}, {"pictures", types}, {"words", words}}.dump() << "\n";
        return {};
    }
    lend::Asked LookAt(const std::string& name) const override {
        using State = lend::Asked::State;
        const fs::path folder = m_folder / name;
        if (!fs::exists(folder)) return {};
        const Json said = Read(folder / "state.json");
        const std::map<std::string, State> states = {{"made", State::Made}, {"failed", State::Failed}};
        const auto state = states.find(said.value("state", ""));
        lend::Asked asked{.state = state == states.end() ? State::Works : state->second, .progress = said.value("progress", ""), .pc = "STUDIO-02", .why = said.value("why", ""), .folder = folder};
        for (const std::string& file : said.value("files", std::vector<std::string>())) asked.files.push_back({folder / file, PathText(fs::path(file).extension()), fs::file_size(folder / file)});
        return asked;
    }
    void KeepAsked(std::set<std::string> wanted) override {
        std::error_code problem;
        for (const auto& each : fs::directory_iterator(m_folder, problem))
            if (each.is_directory() && !wanted.contains(PathText(each.path().filename()))) fs::remove_all(each.path(), problem);
    }

private:
    static Json Read(const fs::path& file) {
        const Json said = Json::parse(next::ReadFile(file), nullptr, false);
        return said.is_object() ? said : Json::object();
    }
    fs::path m_folder;
};

} // namespace

std::unique_ptr<lend::Borrower> StandInBorrower(const fs::path& folder) { return std::make_unique<StandIn>(folder); }

} // namespace next::services
