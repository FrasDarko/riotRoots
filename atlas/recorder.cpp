#include "atlas/recorder.hpp"
#include <chrono>
#include <fstream>
#include <iomanip>
namespace atlas {
namespace {
bool writeCapture(const History& source, const std::filesystem::path& folder, Id marker) {
    std::filesystem::create_directories(folder);
    std::ofstream csv(folder / "frames.csv"), events(folder / "events.jsonl"), meta(folder / "capture.json");
    if (!csv || !events || !meta) {
        return false;
    }
    csv << "world,frame,sim_tick,view,timestamp_ns,revision,work_ms,interval_ms,sim_ms,terrain_ms,renderer_"
           "ms,present_ms,commands_ms,collect_ms,ui_ms,submit_ms,fx_ms,gpu_ms,gpu_status,draws,ui_draws,ui_"
           "vertices,ui_indices,ui_bytes,active,submitted,requested,granted,born,capacity_rejected,hidden,"
           "imgui_allocations,marker\n";
    constexpr const char* labels[] = {"measured", "estimated", "pending", "stale", "lost", "unsupported"};
    Id lost = 0, pending = 0;
    for (size_t n = 0; n < source.frames.count; ++n) {
        auto& f = source.frames[n];
        lost += f.gpuState == Validity::Lost;
        pending += f.gpuState == Validity::Pending;
        csv << f.key.world << ',' << f.key.frame << ',' << f.key.tick << ',' << f.key.view << ',' << f.ns
            << ',' << f.revision << ',' << f.ms << ',' << f.interval << ',' << f.simulation << ','
            << f.prepare << ',' << f.render << ',' << f.present << ',' << f.commands << ',' << f.collect
            << ',' << f.ui << ',' << f.submit << ',' << f.effects << ',';
        if (f.gpuState == Validity::Measured) {
            csv << f.gpu;
        }
        csv << ',' << labels[int(f.gpuState)] << ',' << f.draws << ',' << f.batches << ',' << f.vertices
            << ',' << f.indices << ',' << f.upload << ',' << f.active << ',' << f.visible << ','
            << f.requested << ',' << f.granted << ',' << f.born << ',' << f.rejected << ',' << f.hidden << ','
            << f.allocations << ',' << int(f.key.frame == marker) << '\n';
    }
    for (size_t n = 0; n < source.events.count; ++n) {
        auto& e = source.events[n];
        events << "{\"world\":" << source.frames.last().key.world << ",\"session\":" << e.session
               << ",\"reason\":\"" << e.cause() << "\",\"frame\":" << e.frame << ",\"fx_tick\":" << e.tick
               << ",\"request\":" << e.request << ",\"revision\":" << e.revision
               << ",\"instance\":" << e.instance.index << ",\"generation\":" << e.instance.generation
               << ",\"emitter\":" << e.emitter << ",\"priority\":" << e.priority
               << ",\"limit_per_tick\":" << e.limit << ",\"demand\":" << e.demand
               << ",\"grant\":" << e.granted << ",\"born\":" << e.born
               << ",\"policy_loss\":" << e.demand - e.granted << ",\"capacity_loss\":" << e.capacity << "}\n";
    }
    meta << "{\"schema\":\"atlas/1\",\"world\":" << source.frames.last().key.world << ",\"marker\":" << marker
         << ",\"units\":\"milliseconds and particle births\",\"frames\":" << source.frames.count
         << ",\"duration_s\":" << source.seconds() << ",\"overwritten_frames\":" << source.frames.lost
         << ",\"overwritten_events\":" << source.events.lost << ",\"late_gpu\":" << source.late
         << ",\"pending_gpu\":" << pending << ",\"lost_gpu\":" << lost
         << ",\"bank_bytes\":" << sizeof(History) << "}\n";
    csv.close();
    events.close();
    meta.close();
    return csv && events && meta;
}
} // namespace
Recorder::Recorder(std::filesystem::path folder)
    : destination(std::move(folder)), banks{std::make_unique<History>(), std::make_unique<History>()} {}
void Recorder::arm(bool enabled) {
    armed = enabled;
    marker = deadline = 0;
    consecutive = 0;
}
Status Recorder::trigger(Id frame, Id ns) {
    if (busy() || deadline) {
        return Status::Busy;
    }
    armed = true;
    marker = frame;
    deadline = ns + 2000000000;
    return Status::Applied;
}
void Recorder::append(const Frame& sample, double target) {
    live().frames.push(sample);
    if (!armed || busy()) {
        return;
    }
    if (deadline) {
        if (sample.ns >= deadline) {
            save();
        }
        return;
    }
    consecutive = sample.ms > threshold * target ? consecutive + 1 : 0;
    if (sample.ms > 2 * target || consecutive >= 3) {
        trigger(sample.key.frame, sample.ns);
    }
}
Status Recorder::save() {
    if (busy()) {
        return Status::Busy;
    }
    const auto* frozen = banks[current].get();
    if (!frozen->frames.count) {
        return Status::Invalid;
    }
    writing = true;
    result = 0;
    try {
        worker = std::jthread([this, frozen, mark = marker] {
            const auto start = std::chrono::steady_clock::now();
            try {
                auto folder = destination / ("atlas-" + std::to_string(frozen->frames.last().ns));
                result = writeCapture(*frozen, folder, mark) ? 1 : -1;
            } catch (...) {
                result = -1;
            }
            exportUs = Id(std::chrono::duration_cast<std::chrono::microseconds>(
                              std::chrono::steady_clock::now() - start)
                              .count());
            writing = false;
        });
    } catch (...) {
        writing = false;
        return Status::Busy;
    }
    current ^= 1;
    live().frames.clear();
    live().events.clear();
    live().late = 0;
    arm(false);
    return Status::Applied;
}
void Recorder::wait() {
    if (worker.joinable()) {
        worker.join();
    }
}
} // namespace atlas
