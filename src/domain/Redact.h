#pragma once
#include <string>
#include <string_view>

namespace getup {

// Central log/diagnostic redaction (PLAN.md 9.2). Pure C++: no Qt, no libobs.
// Removes URL path/query/userinfo (stream keys live there) and key=value secrets.
// shortcut: pattern based, so it cannot know a secret that has no recognizable
// shape; the vault-backed known-secret pass is added with P04-01.
std::string redactSecrets(std::string_view text);

} // namespace getup
