#include "process/agents.h"
#include "platform/environment.h"

#include <algorithm>
#include <iterator>
#include <unordered_map>
#include <utility>

namespace aum {
namespace {
using std::chrono::seconds;

auto order(const ProcessEntry& entry) { return std::pair(entry.created, entry.id); }

bool identified(Confidence confidence) { return confidence != Confidence::unknown; }

class Descendants final : public ProcessTable {
public:
    Descendants(std::unique_ptr<ProcessTable> table, std::uint32_t root) : table_(std::move(table)), root_(root) {}

    ProcessList list(const StopToken& stop) override {
        auto all = table_->list(stop);
        std::unordered_map<std::uint32_t, std::uint32_t> parents;
        parents.reserve(all.entries.size());
        for (const auto& entry : all.entries) parents.emplace(entry.id, entry.parent);
        std::erase_if(all.entries, [&](const ProcessEntry& entry) {
            auto id = entry.id;
            for (int depth = 0; depth < AgentFinder::longestChain; ++depth) {
                const auto parent = parents.find(id);
                if (parent == parents.end()) return true;
                if (parent->second == root_) return false;
                id = parent->second;
            }
            return true;
        });
        return all;
    }

    ProcessDetails details(const ProcessEntry& entry, const ProcessList& list, Detail wanted) override {
        return table_->details(entry, list, wanted);
    }

private:
    std::unique_ptr<ProcessTable> table_;
    std::uint32_t root_;
};
} // namespace

AgentFinder::Match AgentFinder::classify(const std::string& name, const std::filesystem::path& program) const {
    const auto named = agentNamed(name);
    const auto location = locate(program, folders_);
    if (location.place == Place::otherProduct) return {};
    if (location.place == Place::installed && (!named || named == location.agent)) {
        return {location.agent, Confidence::confirmed};
    }
    if (!named) return {};
    const bool probable = (location.place == Place::package && named == location.agent) ||
                          isCommandTarget(program, *named, folders_);
    return {named, probable ? Confidence::probable : Confidence::unknown};
}

AgentFinder::Match AgentFinder::identify(ProcessEntry& entry, const ProcessList& list, Memory& next) {
    const auto named = agentNamed(entry.name);
    if (!named && !isGenericName(entry.name)) return {};
    const auto details = table_->details(entry, list, Detail::program);
    if (details.access == Access::gone) return {};
    // Windows tells the creation time only here.
    if (entry.created == 0) entry.created = details.created;
    if (details.program.empty()) return {named, Confidence::unknown, false};
    const auto [place, added] = next.try_emplace({entry.name, details.program.native()});
    if (added) {
        // An unknown program is looked at again, because an update can replace the command meanwhile.
        const auto known = known_.find(place->first);
        const bool keep = known != known_.end() && identified(known->second.confidence);
        place->second = keep ? known->second : classify(entry.name, details.program);
    }
    return place->second;
}

RunningAgents AgentFinder::find(const StopToken& stop) {
    auto list = table_->list(stop);
    RunningAgents result{{}, list.complete};
    struct Member {
        ProcessEntry* entry;
        AgentId agent;
        Match match;
    };
    std::vector<Member> members;
    Memory next;
    for (auto& entry : list.entries) {
        if (stop.stop_requested()) return result;
        if (const auto match = identify(entry, list, next); match.agent) {
            members.push_back({&entry, *match.agent, match});
        }
    }
    known_ = std::move(next);

    // Few programs belong to agents, so only their relations are looked at.
    std::unordered_map<std::uint32_t, std::size_t> byId;
    byId.reserve(members.size());
    for (auto i = 0uz; i < members.size(); ++i) byId.emplace(members[i].entry->id, i);
    // A program belongs to its parent's instance when both are the same agent. An unknown
    // program never joins an identified one.
    const auto parentOf = [&](std::size_t index) {
        const auto& child = members[index];
        const auto found = byId.find(child.entry->parent);
        if (found == byId.end() || found->second == index) return index;
        const auto& parent = members[found->second];
        const bool same = parent.agent == child.agent && identified(parent.match.confidence) == identified(child.match.confidence);
        // A younger parent took over the identifier of the real one. Comparing the identifiers of
        // programs with equal times rules out cycles.
        return same && order(*parent.entry) < order(*child.entry) ? found->second : index;
    };
    std::unordered_map<std::size_t, std::size_t> instanceOf;
    for (auto i = 0uz; i < members.size(); ++i) {
        auto root = i;
        for (int depth = 0; depth < longestChain; ++depth) {
            const auto parent = parentOf(root);
            if (parent == root) break;
            root = parent;
        }
        const auto [place, added] = instanceOf.try_emplace(root, result.instances.size());
        if (added) {
            // The confidence belongs to the shown program. A surer child does not vouch for it.
            const auto& [entry, agent, match] = members[root];
            const bool dated = entry->created != 0 && entry->created <= list.taken;
            const seconds age(dated ? (list.taken - entry->created) / list.unitsPerSecond : 0);
            result.instances.push_back({{entry->id, entry->created}, entry->parent, agent, match.confidence,
                                        RunState::running, 0, age, dated, match.located});
        }
        ++result.instances[place->second].processes;
    }
    std::ranges::sort(result.instances, {}, &AgentInstance::key);
    return result;
}

std::optional<AgentFinder::Launcher> AgentFinder::launcherOf(std::uint32_t id, const StopToken& stop) {
    auto list = table_->list(stop);
    std::unordered_map<std::uint32_t, ProcessEntry*> byId;
    byId.reserve(list.entries.size());
    for (auto& entry : list.entries) byId.emplace(entry.id, &entry);
    const auto created = [&](ProcessEntry& entry) {
        if (entry.created == 0) entry.created = table_->details(entry, list, Detail::creation).created;
        return entry.created;
    };
    auto current = byId.find(id);
    if (current == byId.end()) return std::nullopt;
    auto childCreated = created(*current->second);
    // The limit also ends a cycle.
    for (int depth = 0; depth < longestChain && childCreated != 0; ++depth) {
        const auto parent = byId.find(current->second->parent);
        if (parent == byId.end() || parent == current) break;
        const auto parentCreated = created(*parent->second);
        if (parentCreated == 0 || parentCreated > childCreated) break;
        Memory unused;
        const auto match = identify(*parent->second, list, unused);
        if (match.agent && identified(match.confidence)) {
            return Launcher{*match.agent, match.confidence, {parent->first, parentCreated}};
        }
        current = parent;
        childCreated = parentCreated;
    }
    return std::nullopt;
}

AgentFinder localAgentFinder(const InstallFolders& folders) {
    auto table = systemProcesses();
    if (const auto root = testRoot()) table = onlyDescendants(std::move(table), *root);
    return {std::move(table), resolve(folders)};
}

AgentChanges compare(const std::vector<AgentInstance>& before, const std::vector<AgentInstance>& after) {
    AgentChanges changes;
    std::ranges::set_difference(after, before, std::back_inserter(changes.started), {}, &AgentInstance::key, &AgentInstance::key);
    std::ranges::set_difference(before, after, std::back_inserter(changes.ended), {}, &AgentInstance::key, &AgentInstance::key);
    return changes;
}

std::unique_ptr<ProcessTable> onlyDescendants(std::unique_ptr<ProcessTable> table, std::uint32_t root) {
    return std::make_unique<Descendants>(std::move(table), root);
}

std::optional<std::uint32_t> testRoot() {
    constexpr const char* name = "AUM_TEST_ROOT";
    if (!isSet(name)) return std::nullopt;
    // Every program can descend from number 0. The largest number is never in use.
    const auto root = numberSetting(name).value_or(0);
    return root != 0 ? root : UINT32_MAX;
}

} // namespace aum
