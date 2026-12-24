#include "atlas/bridge.hpp"
#include <filesystem>
#include <fstream>
namespace atlas {
Bridge::Bridge()
    : worker([this] {
          namespace fs = std::filesystem;
          std::error_code error;
          const fs::path directory = "atlas-captures";
          fs::create_directories(directory, error);
          if (error) {
              return;
          }
          while (!stop) {
              Frame frame;
              if (queue.take(frame)) {
                  Frame newer;
                  while (queue.take(newer)) {
                      frame = newer;
                  }
                  std::ofstream out(directory / "live.tmp", std::ios::trunc);
                  out << "{\"world\":" << frame.key.world << ",\"frame\":" << frame.key.frame
                      << ",\"tick\":" << frame.key.tick << ",\"work_ms\":" << frame.ms
                      << ",\"draws\":" << frame.draws << ",\"active\":" << frame.active
                      << ",\"dropped\":" << dropped() << "}";
                  out.close();
                  if (out) {
                      fs::rename(directory / "live.tmp", directory / "live.json", error);
                  }
              }
              std::this_thread::sleep_for(std::chrono::milliseconds(20));
          }
      }) {}
Bridge::~Bridge() {
    stop = true;
}
void Bridge::publish(const Frame& frame) {
    if (frame.ns >= next) {
        queue.publish(frame);
        next = frame.ns + 200000000;
    }
}
} // namespace atlas
