#include "riot/procgen/terrain/jsMath.hpp"

// The reference results come from fdlibm, which both major JavaScript engines use. The C library
// agrees with it except, rarely, in the last bit. Keeping every call behind this file means the
// implementation can be replaced without touching the generator.
namespace riot::terrain::jsm {
double sin(double x) {
    return std::sin(x);
}
double cos(double x) {
    return std::cos(x);
}
double tan(double x) {
    return std::tan(x);
}
double atan(double x) {
    return std::atan(x);
}
double atan2(double y, double x) {
    return std::atan2(y, x);
}
double exp(double x) {
    return std::exp(x);
}
double log2(double x) {
    return std::log2(x);
}
double pow(double base, double exponent) {
    return std::pow(base, exponent);
}
double hypot(double x, double y) {
    return std::hypot(x, y);
}
} // namespace riot::terrain::jsm
