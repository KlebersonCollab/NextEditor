#include "nexthost/services/own_script.h"
#include "platform/files.h"
#include <cstdio>
#include <exception>
#include <format>

/// For tests/test_own_script.py: reads {"entry", "pictures", "words", "number"} and writes the entry as it is kept, why it cannot make
/// that, and the arguments; or {"problem"} when the entry is none.
int main(int count, char** values) {
    using namespace next;
    using namespace next::services;
    if (count != 2) return 2;
    const Json asked = Json::parse(ReadFile(PathFrom(values[1])));
    Json said;
    try {
        const own::Entry entry = own::EntryFrom(asked.at("entry"));
        own::Given given{.number = asked.value("number", -1), .out = "C:/run/out"};
        for (size_t i = 0; i < asked.value("pictures", size_t{0}); ++i) given.pictures.push_back(std::format("C:/run/{}.png", i));
        if (asked.value("words", false)) given.words = "C:/run/words.txt";
        said = {{"entry", own::ToJson(entry)}, {"whyNot", own::WhyNot(entry, given.pictures.size())}, {"arguments", own::ArgumentsOf(entry, given)}};
    } catch (const std::exception& wrong) {
        said = {{"problem", wrong.what()}};
    }
    std::puts(said.dump().c_str());
    return 0;
}
