/// @file
/// @brief One writing bank and one immutable export. Only the worker touches the file system.
/// @code
/// atlas::Recorder capture(folder);
/// capture.arm(true);
/// capture.append(sample,16.67);
/// @endcode
#pragma once
#include "atlas/core.hpp"
#include <filesystem>
#include <memory>
#include <thread>
namespace atlas {
class Recorder {
    std::filesystem::path destination;
    std::array<std::unique_ptr<History>, 2> banks;
    unsigned current{};
    int consecutive{};
    Id deadline{}, marker{};
    std::atomic<bool> writing{};
    std::atomic<int> result{};
    std::atomic<Id> exportUs{};
    std::jthread worker;

public:
    bool armed{};
    double threshold = 1.5;
    explicit Recorder(std::filesystem::path folder);
    History& live() {
        return *banks[current];
    }
    void arm(bool enabled);
    Status trigger(Id frame, Id ns);
    bool busy() const {
        return writing.load();
    }
    bool triggered() const {
        return deadline != 0;
    }
    int outcome() const {
        return result.load();
    }
    double exportMs() const {
        return double(exportUs.load()) * .001;
    }
    void append(const Frame& sample, double target);
    Status save();
    void wait();
};
} // namespace atlas
