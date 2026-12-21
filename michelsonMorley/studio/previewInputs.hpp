/// @file
/// @brief What a preview scenario is made of, between the documents and the run: the effect texts it plays
/// (open documents' active revisions first, then the library's files), how a new revision of an effect
/// enters a history that is already playing, and temporary mutes of emitters.
/// @details
///
/// **Effect texts.** A scene names effects by id. `EffectSources::collect` finds a text for each: the active
/// valid revision of an open effect document when there is one (what the user is editing), else the file
/// the catalog lists for that id, read on the job thread (the UI never waits for a file: the scenario is
/// built without it and again when it arrives, `serial()` grows). Effects that the found ones start through
/// their events' `effect` are collected too, transitively; ids nobody provides are listed as missing.
///
/// **New revisions while playing** (03.1.3, "a change has a known effect"). `updatePreviewEffects` brings
/// the scenario's effects up to the documents. While the preview plays past step 0, a changed effect enters
/// as a live revision at the current step, as a hot reload in the game would: the same layout carries on
/// with the new numbers (parameters ease, particles already born keep theirs, the next births take the
/// new ones), a new layout restarts the instances (`restartChangedLayouts`). While paused, or at step 0,
/// the change becomes the base and the history is replayed to the current step with it: what is shown is
/// exactly the new revision's state at that step. `foldLiveRevisions` is "Replay to Current Time".
///
/// **Mutes** (07.1, Solo / Mute). `mutedVariant` gives a temporary preview text in which muted emitters
/// emit nothing: no bursts, rate 0, and events that would spawn into them never fire (probability 0). So
/// neither their particles nor what those would start, put into the medium or light appear; the document
/// itself is untouched. `soloMutes` mutes every emitter that is neither soloed nor spawned by a soloed one.
///
/// UI thread only (the job's work copies its inputs).
///
/// @code
///   using namespace michelsonMorley;
///   EffectSources sources(jobs);
///   CollectedEffects found = sources.collect({"furnace-burst"}, store, catalog);
///   PreviewEffects effects;
///   updatePreviewEffects(effects, found.effects, clock.step(), clock.playing());
///   RunScenario s = makeScenario(scene, effects.base, quality);
///   s.liveRevisions = effects.live;
///   std::string preview = mutedVariant(text, {"smoke"});      // the smoke emitter is silent
/// @endcode
#pragma once
#include "studio/catalog.hpp"
#include "studio/documentStore.hpp"
#include "studio/jobs.hpp"
#include "studio/previewRun.hpp"

#include <cstdint>
#include <map>
#include <memory>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace michelsonMorley {
/// @brief The effect texts a scenario needs, and what could not be found.
struct CollectedEffects {
    std::vector<EffectText> effects{};        ///< Wanted ones first, then what their events start.
    std::vector<std::string> fromDocuments{}; ///< Ids taken from open documents (their active revision).
    std::vector<std::string> missing{};       ///< Ids no open document and no library file provides.
    std::vector<std::string> reading{};       ///< Ids whose files are being read (the scenario follows).
};

class EffectSources {
public:
    /// @param jobs Borrowed; must outlive this object (completions after its end do nothing).
    explicit EffectSources(JobQueue& jobs);
    ~EffectSources();
    EffectSources(const EffectSources&) = delete;
    EffectSources& operator=(const EffectSources&) = delete;

    /// @brief The texts for `wanted` and for everything their events start (see the file comment).
    CollectedEffects collect(std::span<const std::string> wanted, const DocumentStore& store,
                             const Catalog& catalog, DocumentId preferred = 0);
    /// @return Grows each time a file's text arrives: collect again then.
    std::uint64_t serial() const;

private:
    struct DiskText {
        ContentHash revision = 0;
        std::string text;
        std::vector<std::string> starts; ///< Effects its events start.
    };
    struct State {
        std::map<std::string, DiskText, std::less<>> texts; ///< By relative path.
        std::set<std::string, std::less<>> pending;         ///< Relative paths being read.
        std::uint64_t serial = 0;
        bool alive = true;
    };
    /// @return The effects a text's events start (cached by revision).
    const std::vector<std::string>& startsOf(ContentHash revision, const std::string& text);

    JobQueue& jobs;
    std::shared_ptr<State> state = std::make_shared<State>();
    std::map<ContentHash, std::vector<std::string>> parsedStarts;
};

/// @brief The scenario's effects: the texts its history starts with, and revisions applied while it played.
struct PreviewEffects {
    std::vector<EffectText> base{};
    std::vector<LiveRevision> live{};
    /// @return The newest text of an effect: its last live revision, else its base; null when absent.
    const EffectText* newest(std::string_view id) const;
};
/// @brief Bring the scenario's effects up to `current`, the texts the documents and files hold now.
/// @details New and vanished effects change the base. A changed effect becomes a live revision at `step`
/// when `playing` and `step > 0` (one per effect and step: a newer one at the same step replaces it), else
/// the base takes every newest text (live revisions folded in) and the history replays with it.
/// @return Whether anything changed.
bool updatePreviewEffects(PreviewEffects& effects, std::span<const EffectText> current, std::int64_t step,
                          bool playing);
/// @brief Replay to Current Time: every effect's newest text becomes its base; no live revision remains.
/// @return Whether there was a live revision to fold.
bool foldLiveRevisions(PreviewEffects& effects);

/// @return A preview text of an effect in which the muted emitters emit nothing (see the file comment), or
/// the text unchanged when nothing is muted or it is not JSON.
std::string mutedVariant(const std::string& text, const std::set<std::string>& mutedEmitters);
/// @return The emitters Solo mutes: all but the soloed ones and the emitters their events spawn into.
std::set<std::string> soloMutes(const Json& effect, const std::set<std::string>& soloed);
} // namespace michelsonMorley
