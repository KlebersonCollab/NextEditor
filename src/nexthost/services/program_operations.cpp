#include "nexthost/services/press.h"
#include "nexthost/services/project_files.h"
#include "nexthost/services/services.h"
#include "platform/files.h"
#include "platform/secrets.h"
#include <algorithm>
#include <format>
#include <stdexcept>

/// What the programs of the developer ask, as jobs like those of a session, and the switch of the person for it.
namespace next::services {
namespace {

/// Of all the programs together, so that they leave room for the sessions.
constexpr size_t kMostOfPrograms = 4;

} // namespace

std::string Services::ServiceFor(const std::string& model) const {
    if (model == "auto") return {};
    std::string names;
    for (const Service& service : m_services) {
        if (!service.begin || !service.Can(Kind::Chat)) continue;
        if (model == service.id || model == m_choices.ModelOf(service, Kind::Chat)) return service.id;
        names += std::string(", ") + service.id;
    }
    throw std::runtime_error(std::format("The person chooses the models. Write \"auto\" as the model, or the name of a service: {}", names.substr(std::min<size_t>(2, names.size()))));
}

void Services::TakeProgram(HostBase& host, const std::shared_ptr<ProgramRequest>& request) {
    const auto no = [&](int status, const std::string& why) { request->Give({.status = status, .text = why}); };
    if (m_programJobs.size() >= kMostOfPrograms) return no(429, "Four questions of programs wait already. Ask again in a moment");
    int status = 400;
    try {
        const ProgramQuestion& asked = request->question;
        Work work{.kind = Kind::Chat, .messages = asked.messages, .mostWritten = asked.mostWritten};
        std::string words;
        for (const Work::Message& message : work.messages) words += message.text + "\n";
        if (words.size() > kMostText) throw std::runtime_error(std::format("The text is longer than {} KB", kMostText >> 10));
        if (HasKey(words)) throw std::runtime_error("The text has something in it that looks like a key, and those never go to a service");
        Job job{.asked = ServiceFor(asked.model), .isOfProgram = true};
        status = 403;
        job.project = TrustedProject(host.Store("").parent_path().parent_path(), asked.project);
        status = 503;
        CheckRoom();
        job.work = std::make_shared<const Work>(std::move(work));
        m_programJobs.emplace_back(request, m_jobs->Add(std::move(job)).id);
    } catch (const std::exception& wrong) { no(status, wrong.what()); }
}

void Services::AnswerPrograms() {
    std::erase_if(m_programJobs, [&](const auto& each) {
        const auto& [request, id] = each;
        if (request->hasLeft) m_jobs->Drop(id, "The program that asked ended");
        const Job* job = m_jobs->Find(id);
        if (job && job->state == Job::State::Working) return false;
        if (!job || job->state == Job::State::Failed) request->Give({.status = 503, .text = job ? job->problem : "It is not known any more"});
        else request->Give({.text = job->text, .service = Find(m_services, job->service)->name, .model = job->model, .cost = job->cost, .tokensIn = job->tokensIn, .tokensOut = job->tokensOut, .isCut = job->isCut});
        return true;
    });
}

std::vector<HostOperation> Services::OfPrograms() {
    return {
        {"services.programs", "Lets the programs of a project ask the services at the local address, with a token that the window made and sealed, after the person pressed the button. Without a token it takes it back.", R"({"folder": {"type": "string"}, "press": {"type": "string"}, "sealed": {"type": "string"}})", {"folder"}, RemoteEffect::Changes, static_cast<HostRoles>(HostRole::Window),
         [this](HostBase& host, HostCall& call) -> std::optional<Json> {
             std::string folder = call.Get<std::string>("folder", "");
             const Json known = m_programs.State()["projects"];
             if (const auto same = std::ranges::find_if(known, [&](const Json& each) { return IsSameProject(PathFrom(each.get<std::string>()), PathFrom(folder)); }); same != known.end()) folder = *same;
             if (!call.Has("sealed")) {
                 m_programs.Forget(folder);
                 for (const auto& [request, id] : m_programJobs)
                     if (IsSameProject(PathFrom(request->question.project), PathFrom(folder))) m_jobs->Drop(id, "The person does not let the programs of this project ask any more");
                 host.Log(LogLevel::Info, "services", "The programs of a project may not ask any more");
                 return Changed(host);
             }
             if (!call.take) call.take = AskForPress(host, call, "Only the person lets programs ask, with the button of the page AI Services");
             if (call.take().is_null()) return std::nullopt;
             m_programs.Allow(PathText(TrustedProject(host.Store("").parent_path().parent_path(), folder)), call.Get<std::string>("sealed", ""));
             host.Log(LogLevel::Info, "services", "The programs of a project may ask, with a new token");
             return Changed(host);
         }, true},
    };
}

} // namespace next::services
