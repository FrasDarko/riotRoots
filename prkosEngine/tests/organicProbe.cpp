#include "organicIo.hpp"
#include "prkos/level/constructionIslands.hpp"
#include "procgen/structure/src/planner.hpp"
using namespace probe;
int main() {
    try {
        std::cin.exceptions(std::ios::badbit | std::ios::failbit);
        std::cout << std::setprecision(17);
        std::string command;
        std::cin >> command;
        if (command == "level") {
            const std::string bytes(std::istreambuf_iterator<char>(std::cin), {});
            prkos::ConstructionIslands islands;
            islands.update(prkos::LevelDocument::parse(bytes));
            std::cout << '{';
            bool first = true;
            for (const auto& [id, assembly] : islands.assemblies()) {
                if (!first) {
                    std::cout << ',';
                }
                first = false;
                json(id);
                std::cout << ':';
                json(*assembly.world);
            }
            std::cout << '}';
        } else if (command == "girder") {
            json(girder(path()));
        } else if (command == "column") {
            auto a = anchor();
            double top;
            std::cin >> top;
            json(column(a, top));
        } else if (command == "shoulder") {
            auto p = path();
            auto a = anchor();
            double tip, drop, entropy, neck;
            bool arch;
            std::cin >> tip >> drop >> arch >> entropy >> neck;
            json(shoulder(p, a, tip, drop, arch, entropy, neck));
        } else if (command == "plan" || command == "full" || command == "bench") {
            Input input;
            std::string version, units;
            std::cin >> version >> units;
            if (version != "4.2" || units != "m") {
                throw std::invalid_argument("Unsupported organic envelope");
            }
            std::int64_t seed;
            std::cin >> seed;
            if (seed < 0 || seed > UINT32_MAX) {
                throw std::invalid_argument("Seed outside uint32 range");
            }
            input.seed = static_cast<std::uint32_t>(seed);
            for (size_t i = 0, n = count(80); i < n; ++i) {
                input.paths.push_back(path());
            }
            for (size_t i = 0, n = count(80); i < n; ++i) {
                input.anchors.push_back(anchor());
            }
            for (size_t i = 0, n = count(80); i < n; ++i) {
                auto id = readId();
                Bounds b{};
                std::cin >> b.left >> b.right >> b.top >> b.bottom;
                input.reservations.push_back({id, b});
            }
            if (command == "bench") {
                std::cout << '[';
                for (int i = -3; i < 31; ++i) {
                    Timings times;
                    generate(input, &times);
                    if (i >= 0) {
                        if (i) {
                            std::cout << ',';
                        }
                        std::cout << '[' << times.planningMs << ',' << times.sectionsMs << ','
                                  << times.graphMs << ',' << times.unionMs << ',' << times.totalMs << ']';
                    }
                }
                std::cout << ']';
                return 0;
            }
            auto world = command == "plan" ? planStructure(input) : generate(input);
            json(world);
        } else {
            throw std::invalid_argument("Unknown command");
        }
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
