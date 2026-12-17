#include "prkos/core/id.hpp"

#include <codecvt>
#include <locale>

namespace prkos {
// std::wstring_convert is deprecated since C++17 but remains the only standard UTF-8/UTF-16 codec.
// Both conversions stay in this one translation unit so a replacement touches nothing else.
#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
#endif
Id idFromText(const std::string& text) {
    return std::wstring_convert<std::codecvt_utf8_utf16<char16_t>, char16_t>{}.from_bytes(text);
}

std::string idText(const Id& id) {
    return std::wstring_convert<std::codecvt_utf8_utf16<char16_t>, char16_t>{}.to_bytes(id);
}
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif
} // namespace prkos
