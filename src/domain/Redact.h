#pragma once
#include <string>
#include <string_view>

namespace getup {

// Central log/diagnostic redaction (PLAN.md 9.2). Pure C++: no Qt, no libobs.
// Removes URL path/query/userinfo (stream keys live there), key=value secrets and every known secret.
// Any thread.
std::string redactSecrets(std::string_view text);

// From now on this exact text is removed too: a stream key has no recognizable shape. Under 6 characters it is ignored,
// because it would garble ordinary words; real keys are far longer. With %XX in it, the decoded text is removed as well.
void addKnownSecret(std::string secret);

} // namespace getup
