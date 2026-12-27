#include "app/groups.h"
#include <algorithm>
#include <numeric>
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
