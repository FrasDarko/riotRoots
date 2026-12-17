#include "lab.hpp"

#include <stdexcept>

namespace foundry {
prkos::organic::Input exampleInput(int index, std::uint32_t seed) {
    // Authored 4.2 examples. The UTF-16 identifiers are compatibility data used to derive local seeds.
    switch (index) {
    case 0:
        return {.seed = seed,
                .paths = {{u"Kruna", {{-4.2, 0}, {6.4, 0}}}},
                .anchors = {{u"S1", {0, 6.4}}},
                .reservations = {}};
    case 1:
        return {.seed = seed,
                .paths = {{u"Donji podest", {{-5.6, 1}, {0.35, 1}}},
                          {u"Desna galerija", {{0.8, -3.7}, {6.3, -3.7}}},
                          {u"Vrh", {{-3.9, -8.5}, {1.7, -8.5}}}},
                .anchors = {{u"S1", {0, 5.7}}},
                .reservations = {}};
    case 2:
        return {.seed = seed,
                .paths = {{u"Donja galerija", {{1, 0}, {13.6, 0}}},
                          {u"Istočni podest", {{14.2, -1.3}, {25, -1.3}}},
                          {u"Radna galerija", {{-0.8, -4.3}, {13, -4.3}}},
                          {u"Istak", {{18.7, -6.1}, {26.8, -6.1}}},
                          {u"Gornji ophod",
                           {{-1.2, -10.5}, {6, -10.5}, {10.5, -10}, {14, -8.7}, {23, -8.7}, {27.1, -9.1}}}},
                .anchors = {{u"Zapad", {1.1, 4.2}}, {u"Sredina", {12.7, 4.2}}, {u"Istok", {23.4, 4.2}}},
                .reservations = {}};
    case 3:
        return {.seed = seed,
                .paths = {{u"Ulaz", {{-3.5, 0}, {1.2, 0}}},
                          {u"Donja veza", {{-0.9, -3.5}, {9.8, -3.5}}},
                          {u"Zapadni balkon", {{-4.2, -6.7}, {0.4, -6.7}}},
                          {u"Istočni balkon", {{5.2, -8.8}, {11, -8.8}}},
                          {u"Srednji podest", {{-0.9, -11.6}, {3.6, -11.6}}},
                          {u"Gornja veza", {{-0.7, -15.5}, {8.8, -15.5}}},
                          {u"Vidikovac", {{-3.6, -19.4}, {0.9, -19.4}}},
                          {u"Kruna tornja", {{-0.9, -24.3}, {2.3, -24.3}, {5.8, -23}, {8.8, -22.7}}}},
                .anchors = {{u"Visoka os", {0, 4.1}}, {u"Bočna os", {7.2, 4.1}}},
                .reservations = {}};
    case 4:
        return {.seed = seed,
                .paths = {{u"Hodni profil",
                           {{0, 0},
                            {4.6, 0},
                            {6.1, -0.28},
                            {10, -2.7},
                            {12.2, -3.5},
                            {17, -3.5},
                            {19.5, -2.9},
                            {21.6, -1.8},
                            {25, -1.8},
                            {28.3, -0.8},
                            {32.4, 1.1},
                            {35, 1.5},
                            {40, 1.5}}}},
                .anchors = {{u"S1", {1.3, 5.2}},
                            {u"S2", {8, 5.2}},
                            {u"S3", {15.4, 5.2}},
                            {u"S4", {23.6, 5.2}},
                            {u"S5", {31.3, 5.2}},
                            {u"S6", {38.5, 5.2}}},
                .reservations = {}};
    case 5:
        return {
            .seed = seed,
            .paths = {{u"Lijevi podest", {{-1.3, 1.1}, {6.8, 1.1}}},
                      {u"Silazna veza", {{3.2, -3.6}, {6.3, -3.6}, {14, -0.7}, {19, -0.7}}},
                      {u"Uvučena galerija", {{2.2, -6.3}, {13.4, -6.3}}},
                      {u"Gornji luk",
                       {{8, -10.3}, {12.8, -10.3}, {16, -11.1}, {20, -13.6}, {24, -14.3}, {29, -14.3}}},
                      {u"Istočna rampa", {{21.2, -3.2}, {24.5, -3.2}, {28.8, -6.1}, {32, -6.1}}}},
            .anchors = {{u"Lijevo", {3, 5.1}}, {u"Središte", {13.2, 2.6}}, {u"Visoko krilo", {25.6, 5.8}}},
            .reservations = {}};
    case 6:
        return {.seed = seed,
                .paths = {{u"Lijevi ulaz", {{-11, 0}, {-1.7, 0}}},
                          {u"Desni ulaz", {{2.2, -1}, {11.8, -1}}},
                          {u"Lijeva etaža", {{-9.8, -5.5}, {-1.8, -5.5}}},
                          {u"Desna etaža", {{1.9, -8}, {9.4, -8}}}},
                .anchors = {{u"L", {-6.1, 5}}, {u"D", {6.8, 4}}, {u"Rezervirana os", {0, 4.8}}},
                .reservations = {{u"Okomiti prolaz", {-1.1, 1.2, -12, 6}}}};
    case 7:
        return {.seed = seed,
                .paths = {{u"Donji nacrt", {{-7, 0.5}, {6, 0.5}}},
                          {u"Gornji nacrt", {{-4.6, -4.3}, {3.9, -4.3}}}},
                .anchors = {},
                .reservations = {}};
    case 8:
        return {.seed = seed,
                .paths = {{u"Donji ophod", {{-0.6, 3.1}, {23.4, 3.1}}},
                          {u"Zapadna galerija", {{-1.25, -0.9}, {5.5, -0.9}}},
                          {u"Istočna galerija", {{16.9, -2.9}, {24.2, -2.9}}}},
                .anchors = {{u"Zapadni dosjed", {1.6, 6.6}},
                            {u"Srednji dosjed", {11.5, 6.6}},
                            {u"Istočni dosjed", {21.8, 6.6}}},
                .reservations = {}};
    default:
        throw std::out_of_range("Unknown organic example");
    }
}
} // namespace foundry
