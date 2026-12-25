#pragma once
// Saved and working versions are shared by attachment history, without per-key bookkeeping.
#include "core/style_sheet.hpp"
#include <memory>
namespace ep {
struct StyleSession {
    std::string path; // Native file path; document headers keep DOS paths separately.
    std::shared_ptr<const StyleSheet> saved, working, discarded; // Immutable versions, compared by identity.
    // No means this precise version was explicitly declined; another edit asks again.
    bool dirty() const { return working != saved && working != discarded; }
};
}
