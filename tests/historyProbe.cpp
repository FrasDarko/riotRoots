/// @file Measure authored-history latency and peak resident memory externally with GNU time.
#include "../apps/foundry/editSession.hpp"
#include <chrono>
#include <iostream>
int main() {
    foundry::EditSession session;
    riot::LevelDocument document;
    // Survey-sized intent without derived geometry isolates the cost of retaining authored revisions.
    for (int i = 0; i < 200; ++i) {
        document.authored.reservations.push_back({document.allocateId("space"), {i * 3., i * 3. + 1, 0, 1}});
    }
    session.replace(std::move(document));
    const auto owner = session.document().authored.reservations.front().id;
    auto start = std::chrono::steady_clock::now();
    for (int i = 0; i < 2000; ++i) {
        session.translate(owner, {.125, 0});
    }
    auto elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    size_t restored = 0;
    while (session.undo()) {
        ++restored;
    }
    std::cout << "edits=2000 restored=" << restored << " edit_seconds=" << elapsed << '\n';
    return restored == 2000 && session.document().authored.reservations.front().bounds.left == 0 ? 0 : 1;
}
