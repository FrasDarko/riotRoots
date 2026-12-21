// Tests of content identities and derived seeds (studio/hashing.hpp).
#include "studio/hashing.hpp"
#include "tests/testing.hpp"

using namespace michelsonMorley;
using michelsonMorley::testing::require;

MM_TEST(contentHashIsTheText) {
    require(contentHash("{\"id\": \"a\"}") == contentHash("{\"id\": \"a\"}"), "equal texts are one revision");
    require(contentHash("{\"id\": \"a\"}") != contentHash("{\"id\": \"b\"}"), "a changed byte is a new one");
    require(contentHash("") != contentHash(" "), "even whitespace counts");
}

MM_TEST(derivedSeedsAreStable) {
    require(derivedSeed(4821, "boom-1") == derivedSeed(4821, "boom-1"), "same scenario and id, same seed");
    require(derivedSeed(4821, "boom-1") != derivedSeed(4821, "boom-2"), "another id, another seed");
    require(derivedSeed(4821, "boom-1") != derivedSeed(4822, "boom-1"), "another scenario, another seed");
}
