/// @file
/// @brief Optional local numeric snapshot feed. No sockets or incoming commands in the game.
/// @code
/// atlas::Bridge bridge;
/// bridge.publish(frame);
/// @endcode
#pragma once
#include "atlas/core.hpp"
#include <thread>
namespace atlas {
class Bridge {
    Mailbox<Frame, 3> queue;
    std::atomic<bool> stop{};
    Id next{};
    std::jthread worker;

public:
    Bridge();
    ~Bridge();
    void publish(const Frame& frame);
    Id dropped() const {
        return queue.lost;
    }
};
} // namespace atlas
