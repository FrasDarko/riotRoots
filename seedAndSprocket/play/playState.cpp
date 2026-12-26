#include "play/playState.hpp"
#include "play/session.hpp"

#include <bit>

namespace seedAndSprocket::play {
std::vector<double> playState(const Session& s) {
    std::vector<double> out;
    for (int i = 0; i < s.batterCount(); ++i) {
        const Batter& b = s.batter(i);
        out.insert(out.end(),
                   {b.body.position.x, b.body.position.y, b.body.velocity.x, b.body.velocity.y,
                    static_cast<double>(b.body.facing), b.body.onGround ? 1.0 : 0.0, b.drawnPosition.x,
                    b.drawnPosition.y, static_cast<double>(b.clock.number()), b.meet.aimDeg, b.meet.k,
                    static_cast<double>(b.animator().swingState().phase), b.animator().swingState().t});
    }
    for (int i = 0; i < s.crawlerCount(); ++i) {
        const auto& p = s.crawler(i).pose();
        out.insert(out.end(), {p.position.x, p.position.y, p.position.z, p.pitchRad});
    }
    for (const Seed& d : s.seeds().all()) {
        out.insert(out.end(), {static_cast<double>(d.id), static_cast<double>(d.kind), d.ball.position.x,
                               d.ball.position.y, d.ball.velocity.x, d.ball.velocity.y, d.ball.rotationRad,
                               d.drawnPosition.x, d.drawnPosition.y, d.restSeconds,
                               static_cast<double>(d.ball.bounces), d.hit ? d.hit->speed : -1.0});
    }
    return out;
}

std::vector<double> playEvents(const Session& s) {
    std::vector<double> out;
    for (const PlayEvent& e : s.events()) {
        out.insert(out.end(), {static_cast<double>(e.kind), static_cast<double>(e.character),
                               static_cast<double>(e.seed), static_cast<double>(e.thing), e.point.x,
                               e.point.y, e.speed, e.value});
    }
    return out;
}

std::uint64_t digestOf(std::span<const double> state, std::uint64_t before) {
    std::uint64_t digest = before;
    for (const double value : state) {
        const auto bits = std::bit_cast<std::uint64_t>(value);
        for (int byte = 0; byte < 8; ++byte) {
            digest = (digest ^ ((bits >> (8 * byte)) & 0xff)) * 0x100000001b3u;
        }
    }
    return digest;
}
} // namespace seedAndSprocket::play
