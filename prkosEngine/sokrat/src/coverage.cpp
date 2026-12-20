#include "prkos/sokrat/coverage.hpp"

namespace prkos::sokrat {
void coverFrom(const Cells& wanted, std::span<const Source> sources, Cover& out) {
    out.pieces.clear();
    out.rest.clear();
    if (wanted.empty()) {
        return;
    }
    out.rest.push_back(wanted);
    for (const Source& source : sources) {
        if (out.rest.empty()) {
            break;
        }
        if (source.cells.meet(wanted).empty()) {
            continue;
        }
        out.scratch.clear();
        for (const Cells& left : out.rest) {
            const Cells both = left.meet(source.cells);
            if (both.empty()) {
                out.scratch.push_back(left);
                continue;
            }
            out.pieces.push_back({both, source.id});
            // what is left round it: above and below over the whole width, then beside it
            for (const Cells& part :
                 {Cells{left.x0, left.y0, left.x1, both.y0}, Cells{left.x0, both.y1, left.x1, left.y1},
                  Cells{left.x0, both.y0, both.x0, both.y1}, Cells{both.x1, both.y0, left.x1, both.y1}}) {
                if (!part.empty()) {
                    out.scratch.push_back(part);
                }
            }
        }
        std::swap(out.rest, out.scratch);
    }
}
} // namespace prkos::sokrat
