#include "app/groups.h"
#include <algorithm>
#include <numeric>
#include <optional>
#include <utility>

namespace next {
namespace {

void CollectGroups(const GroupNode& node, std::vector<int>& groups) {
    if (node.IsGroup()) return groups.push_back(node.group);
    for (const GroupNode& child : node.children) CollectGroups(child, groups);
}

/// A child that is a branch laid out the same way as its parent gives its children to the parent.
void Flatten(GroupNode& node, size_t index) {
    GroupNode& child = node.children[index];
    if (child.IsGroup() || child.isRow != node.isRow) return;
    const float share = node.shares[index];
    std::vector<GroupNode> inner = std::move(child.children);
    std::vector<float> innerShares = std::move(child.shares);
    node.children.erase(node.children.begin() + static_cast<std::ptrdiff_t>(index));
    node.shares.erase(node.shares.begin() + static_cast<std::ptrdiff_t>(index));
    for (size_t i = 0; i < inner.size(); ++i) {
        node.children.insert(node.children.begin() + static_cast<std::ptrdiff_t>(index + i), std::move(inner[i]));
        node.shares.insert(node.shares.begin() + static_cast<std::ptrdiff_t>(index + i), share * innerShares[i]);
    }
}

/// Makes a branch in the place of a node, with the node as its only child.
void Wrap(GroupNode& node, bool isRow) {
    GroupNode old = std::move(node);
    node = GroupNode{};
    node.isRow = isRow;
    node.children.push_back(std::move(old));
    node.shares = {1.0f};
}

/// The new child gets its share from the child `from` when that one has enough, or from each of the others its part.
void AddChild(GroupNode& branch, size_t at, GroupNode child, float share, std::optional<size_t> from = {}) {
    constexpr float kLeast = 0.05f;
    share = std::clamp(share, kLeast, 1 - kLeast);
    if (from && branch.shares[*from] - share >= kLeast) branch.shares[*from] -= share;
    else
        for (float& each : branch.shares) each *= 1 - share;
    branch.children.insert(branch.children.begin() + static_cast<std::ptrdiff_t>(at), std::move(child));
    branch.shares.insert(branch.shares.begin() + static_cast<std::ptrdiff_t>(at), share);
}

/// The branch that has this group as a child, null when the group is alone or not there.
const GroupNode* ParentOf(const GroupNode& node, int group) {
    for (const GroupNode& child : node.children) {
        if (child.IsGroup() && child.group == group) return &node;
        if (const GroupNode* found = ParentOf(child, group)) return found;
    }
    return nullptr;
}

bool HasAny(const GroupNode& node, const std::vector<int>& groups) {
    return std::ranges::any_of(groups, [&](int group) { return FindGroup(node, group) != nullptr; });
}
bool HasAll(const GroupNode& node, const std::vector<int>& groups) {
    return std::ranges::all_of(groups, [&](int group) { return FindGroup(node, group) != nullptr; });
}

} // namespace

GroupNode* FindGroup(GroupNode& root, int group) { return const_cast<GroupNode*>(FindGroup(std::as_const(root), group)); }

const GroupNode* FindGroup(const GroupNode& root, int group) {
    if (root.IsGroup()) return root.group == group ? &root : nullptr;
    for (const GroupNode& child : root.children)
        if (const GroupNode* found = FindGroup(child, group)) return found;
    return nullptr;
}

std::vector<int> GroupsOf(const GroupNode& root) {
    std::vector<int> groups;
    CollectGroups(root, groups);
    return groups;
}

bool SplitGroup(GroupNode& node, int group, int added, Side side) {
    const bool isRow = side == Side::Left || side == Side::Right, isAfter = side == Side::Right || side == Side::Down;
    GroupNode fresh;
    fresh.group = added;
    if (node.IsGroup()) {
        if (node.group != group) return false;
        GroupNode old = std::move(node);
        node = GroupNode{};
        node.isRow = isRow;
        node.children.resize(2);
        node.children[isAfter ? 0 : 1] = std::move(old);
        node.children[isAfter ? 1 : 0] = std::move(fresh);
        node.shares = {0.5f, 0.5f};
        return true;
    }
    for (size_t i = 0; i < node.children.size(); ++i) {
        GroupNode& child = node.children[i];
        if (child.IsGroup() && child.group == group && node.isRow == isRow) {
            const float half = node.shares[i] / 2;
            node.shares[i] = half;
            const auto at = static_cast<std::ptrdiff_t>(i + (isAfter ? 1 : 0));
            node.children.insert(node.children.begin() + at, std::move(fresh));
            node.shares.insert(node.shares.begin() + at, half);
            return true;
        }
        if (SplitGroup(child, group, added, side)) return true;
    }
    return false;
}

bool AddGroupAtRight(GroupNode& node, int beside, int added, float width) {
    GroupNode fresh;
    fresh.group = added;
    if (node.IsGroup()) {
        if (node.group != beside) return false;
        Wrap(node, true);
        AddChild(node, 1, std::move(fresh), width);
        return true;
    }
    for (size_t i = 0; i < node.children.size(); ++i) {
        const GroupNode& child = node.children[i];
        if (node.isRow && child.IsGroup() && child.group == beside) return AddChild(node, i + 1, std::move(fresh), width), true;
        if (AddGroupAtRight(node.children[i], beside, added, node.isRow ? width / node.shares[i] : width)) return true;
    }
    return false;
}

bool PutGroupBack(GroupNode& root, const GroupNode& before, int group) {
    const GroupNode* parent = ParentOf(before, group);
    if (!parent) return false;
    const std::vector<GroupNode>& old = parent->children;
    const size_t place = static_cast<size_t>(std::ranges::find_if(old, [&](const GroupNode& child) { return child.IsGroup() && child.group == group; }) - old.begin());
    GroupNode* node = &root;
    if (parent != &before) {
        // The smallest part of the tree that has all that is left of the groups beside it.
        std::vector<int> beside = GroupsOf(*parent);
        std::erase_if(beside, [&](int each) { return !FindGroup(root, each); });
        if (beside.empty()) return false;
        for (GroupNode* inner = node; inner;) {
            node = inner;
            const auto found = std::ranges::find_if(node->children, [&](const GroupNode& child) { return HasAll(child, beside); });
            inner = found == node->children.end() ? nullptr : &*found;
        }
    }
    if (node->IsGroup() || node->isRow != parent->isRow) Wrap(*node, parent->isRow);
    // Where the groups of a child from before are now, by the first or by the last child that has one of them.
    const auto now = [&](size_t child, bool isLast) {
        std::optional<size_t> found;
        const std::vector<int> wanted = GroupsOf(old[child]);
        for (size_t i = 0; i < node->children.size(); ++i)
            if ((!found || isLast) && HasAny(node->children[i], wanted)) found = i;
        return found;
    };
    const bool isFirst = place == 0, isLast = place + 1 == old.size();
    size_t at = isFirst ? 0 : node->children.size();
    if (!isFirst && !isLast) {
        if (const std::optional<size_t> left = now(place - 1, true)) at = *left + 1;
        else if (const std::optional<size_t> right = now(place + 1, false)) at = *right;
    }
    // RemoveGroup gave its room to the child after it, or to the one before when it was the last.
    AddChild(*node, at, old[place], parent->shares[place], isLast ? now(place - 1, true) : now(place + 1, false));
    SettleTree(root);
    return true;
}

float WidthOf(const GroupNode& root, int group) {
    if (root.IsGroup()) return root.group == group ? 1.0f : 0.0f;
    for (size_t i = 0; i < root.children.size(); ++i)
        if (const float width = WidthOf(root.children[i], group); width > 0) return root.isRow ? width * root.shares[i] : width;
    return 0;
}

bool RemoveGroup(GroupNode& node, int group) {
    if (node.IsGroup()) return false;
    for (size_t i = 0; i < node.children.size(); ++i) {
        GroupNode& child = node.children[i];
        if (child.IsGroup() && child.group == group) {
            const float share = node.shares[i];
            node.children.erase(node.children.begin() + static_cast<std::ptrdiff_t>(i));
            node.shares.erase(node.shares.begin() + static_cast<std::ptrdiff_t>(i));
            node.shares[std::min(i, node.shares.size() - 1)] += share;
            if (node.children.size() == 1) {
                GroupNode only = std::move(node.children.front());
                node = std::move(only);
            }
            return true;
        }
        if (!child.IsGroup() && RemoveGroup(child, group)) {
            Flatten(node, i);
            return true;
        }
    }
    return false;
}

void SettleTree(GroupNode& node) {
    if (node.IsGroup()) return node.shares.clear();
    node.shares.resize(node.children.size(), 1.0f / static_cast<float>(node.children.size()));
    for (float& share : node.shares) share = std::max(share, 0.01f);
    for (size_t i = node.children.size(); i-- > 0;) {
        SettleTree(node.children[i]);
        Flatten(node, i);
    }
    if (node.children.size() == 1) {
        GroupNode only = std::move(node.children.front());
        node = std::move(only);
        return;
    }
    const float sum = std::accumulate(node.shares.begin(), node.shares.end(), 0.0f);
    for (float& share : node.shares) share /= sum;
}

} // namespace next
