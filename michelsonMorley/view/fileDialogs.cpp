#include "view/fileDialogs.hpp"

#include <memory>
#include <mutex>

namespace michelsonMorley::view {
namespace {
std::mutex lock;
std::vector<FileAnswer> answers;

const SDL_DialogFileFilter jsonFilter[] = {{"JSON documents", "json"}};

void SDLCALL answered(void* userdata, const char* const* files, int) {
    std::unique_ptr<std::string> tag(static_cast<std::string*>(userdata));
    if (!files || !files[0]) {
        return; // cancelled, or an error: nothing to do
    }
    std::lock_guard<std::mutex> l(lock);
    answers.push_back({*tag, std::filesystem::path(files[0])});
}
} // namespace

void askOpenFile(SDL_Window* window, const std::filesystem::path& folder, std::string tag) {
    const std::string start = folder.string();
    SDL_ShowOpenFileDialog(answered, new std::string(std::move(tag)), window, jsonFilter, 1, start.c_str(),
                           false);
}

void askSaveFile(SDL_Window* window, const std::filesystem::path& proposed, std::string tag) {
    const std::string start = proposed.string();
    SDL_ShowSaveFileDialog(answered, new std::string(std::move(tag)), window, jsonFilter, 1, start.c_str());
}

std::vector<FileAnswer> takeAnswers() {
    std::lock_guard<std::mutex> l(lock);
    std::vector<FileAnswer> out;
    out.swap(answers);
    return out;
}
} // namespace michelsonMorley::view
