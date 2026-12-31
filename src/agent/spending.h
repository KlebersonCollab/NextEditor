#pragma once
#include <array>
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace next {

/// What a token costs beside one of new input, by the price list (https://platform.claude.com/docs/en/about-claude/pricing, read on
/// 2026-12-29): written to the cache for 5 minutes or for 1 hour, read from it, and output. Reading is that of Opus 5.6, see OfModel.
namespace price {
/// Dollars for a million tokens of new input of Opus 5.6.
inline constexpr double kOpusInput = 4;
inline constexpr double kWritten = 1.25, kWrittenHour = 2, kRead = 0.05, kOutput = 5;

struct Model {
    /// New input beside that of Opus 5.6, and reading the cache beside the new input of this model.
    double input = 1, read = kRead;
    /// One that is not on the list counts as Opus 5.6.
    bool isKnown = false;
};

/// By the name from NameOfModelId. Haiku 5.5 costs more for a request with a `context` over 100 thousand tokens.
Model OfModel(std::string_view name, double context);
}

/// "claude-opus-4-5-20251101" is "Opus 4.5". That of another company stays as it is.
std::string NameOfModelId(std::string_view id);

/// What one model did in some days. The parts are tokens, the cost is as in SpendingDays.
struct SpendingModel {
    std::string name;
    double cost = 0;
    /// Of the agents.
    double agents = 0;
    /// Not read from the cache: what was written to it counts too.
    double input = 0;
    double read = 0;
    double output = 0;
    bool isKnown = false;
};

/// What the table of models chose for one kind of work of agents, by the counts of python/nexteditor_model.py.
struct TableLine {
    std::string kind, model;
    int agents = 0;
    /// Of these, those that began with the model of the table, and not only would have.
    int changed = 0;
    /// What the same tokens cost less with the smaller model, as in SpendingDays: saved by the changed ones, and by the others if they were.
    double saved = 0, saves = 0;
};

/// What came of the work of agents, by the same counts: one kind of work that began with one model. An agent that began the work of
/// another one again is a part of that piece, with its cost. Whether a piece was accepted is a guess: nobody sent it back and its last
/// check did not fail. Only agents whose end was counted are here.
struct WorkLine {
    std::string kind, model;
    int pieces = 0;
    int accepted = 0;
    /// Failed or were sent back at least once.
    int back = 0;
    /// Failed twice, and those of them that a stronger model began again.
    int failedTwice = 0, wentUp = 0;
    /// Of all of them, as in SpendingDays.
    double cost = 0;

    double BackShare() const { return pieces > 0 ? static_cast<double>(back) / pieces : 0; }
    /// Dollars for an accepted one, with what those cost that were not. Below 0 when none was accepted.
    double Dollars() const { return accepted > 0 ? cost * price::kOpusInput / 1e6 / accepted : -1; }
    void Add(const WorkLine& other);
};

/// What some days cost, in tokens of new input of Opus 5.6 by the price list: cache written 1.25, or 2 for one hour, cache read 0.05,
/// output 5, and each model by its own price. It is for comparing, and is not a bill.
struct SpendingDays {
    enum Output { Thinking, Commands, Files, Agents, OtherTools, Answers, BetweenSteps, OutputCount };

    double cost = 0;
    double written = 0;
    double read = 0;
    double output = 0;
    /// Of the agents, and not of the main conversations.
    double agents = 0;
    /// Written again because the cache had ended, and how often.
    double again = 0;
    int lost = 0;
    /// In requests with less than 100 thousand tokens of context, with less than 200 thousand, and with more.
    std::array<double, 3> bySize{};
    /// Tokens, not cost.
    std::array<double, OutputCount> outputs{};
    /// How the cost would change if the agents had a cache of one hour. Below 0 it saves.
    double hourCache = 0;
    int requests = 0;
    /// The largest cost first.
    std::vector<SpendingModel> models;
    /// Agents that the table of models looked at, and the lines of it that chose a smaller model. Only of the last 7 days.
    int looked = 0;
    std::vector<TableLine> table;
    /// By the kind, and then the dearest model first.
    std::vector<WorkLine> work;

    double Share(double part) const { return cost > 0 ? part / cost : 0; }
};

/// The 7 days until now, and the 7 days before them.
struct SpendingWeeks {
    SpendingDays now;
    SpendingDays before;
};

/// A smaller model beside the dearer ones for one kind of work, in both weeks.
struct WorkVerdict {
    WorkLine smaller, dearer;
    /// There are enough pieces of both to say something.
    bool isJudged = false;
    /// An accepted piece costs more with the smaller one, or many more came back.
    bool isPoor = false;
};
/// The pieces of work after which the smaller model is judged.
inline constexpr int kEnoughWork = 20;
/// `model` is a family, such as "Haiku". Nothing when no piece of this kind began with it.
WorkVerdict JudgeWork(const SpendingWeeks& weeks, const std::string& kind, const std::string& model);

struct Spending {
    SpendingWeeks all;
    SpendingWeeks project;
    int files = 0;
};

/// How far the reading is, for the screen.
struct SpendingProgress {
    std::atomic<uint64_t> read = 0;
    std::atomic<uint64_t> all = 0;
};

/// Reads the files of Claude Code in these folders of accounts. Only sizes and names of tools are taken, no text. They can have many
/// GB, so it is for another thread, and each file is read from where the two weeks begin. `project` is the folder that is open, `counts`
/// the file of the table of models, `now` in seconds.
Spending ReadSpending(const std::vector<std::filesystem::path>& accounts, const std::filesystem::path& project, const std::filesystem::path& counts, int64_t now, SpendingProgress& progress);

} // namespace next
