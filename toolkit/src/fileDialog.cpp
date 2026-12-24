#include "toolkit/fileDialog.hpp"

#include <mutex>
#include <utility>

namespace toolkit {

/// Shared with the platform's callback, which may come after the editor has gone.
struct PathPicker::Answer {
    std::mutex mutex;
    std::optional<std::string> path;
    std::string problem;
    std::string kind, pattern; ///< What the filter borrows while the dialog is open.
    SDL_DialogFileFilter filter{};
};

void PathPicker::open(SDL_Window* window, const std::string& kind, const std::string& pattern) {
    answer_ = std::make_shared<Answer>();
    answer_->kind = kind;
    answer_->pattern = pattern;
    answer_->filter = {answer_->kind.c_str(), answer_->pattern.c_str()};
    auto* held = new std::shared_ptr<Answer>(answer_); // the callback's own, deleted by it
    SDL_ShowOpenFileDialog(
        [](void* data, const char* const* files, int) {
            const std::unique_ptr<std::shared_ptr<Answer>> answer(
                static_cast<std::shared_ptr<Answer>*>(data));
            const std::scoped_lock lock((*answer)->mutex);
            if (!files) {
                (*answer)->problem = SDL_GetError();
            } else if (*files) {
                (*answer)->path = *files;
            }
        },
        held, window, &answer_->filter, 1, nullptr, false);
}

std::optional<std::string> PathPicker::take() {
    if (!answer_) {
        return std::nullopt;
    }
    const std::scoped_lock lock(answer_->mutex);
    return std::exchange(answer_->path, std::nullopt);
}

std::string PathPicker::problem() {
    if (!answer_) {
        return {};
    }
    const std::scoped_lock lock(answer_->mutex);
    return std::exchange(answer_->problem, {});
}

} // namespace toolkit
