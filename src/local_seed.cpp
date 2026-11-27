#include "riot/local_seed.hpp"

#include <stdexcept>

namespace riot {
namespace {
bool highSurrogate(char16_t unit) {
    return unit >= 0xd800 && unit <= 0xdbff;
}

bool lowSurrogate(char16_t unit) {
    return unit >= 0xdc00 && unit <= 0xdfff;
}

void appendEscape(std::u16string& json, char16_t unit) {
    constexpr std::u16string_view digits = u"0123456789abcdef";
    json += u"\\u";
    for (int shift : {12, 8, 4, 0}) {
        json += digits[(unit >> shift) & 15];
    }
}

// Match well-formed JSON.stringify, including lone surrogate escaping and the five short control escapes.
void appendString(std::u16string& json, std::u16string_view value) {
    json += u'"';
    for (std::size_t i = 0; i < value.size(); ++i) {
        const auto unit = value[i];
        switch (unit) {
        case u'"':
            json += u"\\\"";
            break;
        case u'\\':
            json += u"\\\\";
            break;
        case u'\b':
            json += u"\\b";
            break;
        case u'\f':
            json += u"\\f";
            break;
        case u'\n':
            json += u"\\n";
            break;
        case u'\r':
            json += u"\\r";
            break;
        case u'\t':
            json += u"\\t";
            break;
        default:
            if (highSurrogate(unit) && i + 1 < value.size() && lowSurrogate(value[i + 1])) {
                json += unit;
                json += value[++i];
            } else if (unit < 32 || highSurrogate(unit) || lowSurrogate(unit)) {
                appendEscape(json, unit);
            } else {
                json += unit;
            }
        }
    }
    json += u'"';
}

std::u16string serializeKeys(std::span<const SeedKey> keys) {
    std::u16string json = u"[";
    for (const auto& key : keys) {
        if (json.size() > 1) {
            json += u',';
        }
        if (const auto* text = std::get_if<std::u16string_view>(&key)) {
            appendString(json, *text);
        } else {
            constexpr std::int64_t maxSafeInteger = 9007199254740991;
            const auto index = std::get<std::int64_t>(key);
            if (index < -maxSafeInteger || index > maxSafeInteger) {
                throw std::invalid_argument("Seed index exceeds the JavaScript safe integer range");
            }
            const auto digits = std::to_string(index);
            json.append(digits.begin(), digits.end());
        }
    }
    json += u']';
    return json;
}
} // namespace

std::u16string compositeId(std::initializer_list<SeedKey> keys) {
    return serializeKeys(std::span{keys.begin(), keys.size()});
}

std::u16string mountId(std::u16string_view module, std::u16string_view socket) {
    const SeedKey keys[]{module, socket};
    return serializeKeys(keys);
}

std::uint32_t localSeed(std::uint32_t seed, std::span<const SeedKey> keys) {
    const auto json = serializeKeys(keys);
    for (std::size_t i = 0; i < json.size(); ++i) {
        // for...of advances a full code point; charCodeAt(0) contributes only its first unit.
        seed = (seed ^ json[i]) * 16777619u;
        if (highSurrogate(json[i]) && i + 1 < json.size() && lowSurrogate(json[i + 1])) {
            ++i;
        }
    }
    return seed;
}

std::uint32_t localSeed(std::uint32_t seed, std::initializer_list<SeedKey> keys) {
    return localSeed(seed, std::span{keys.begin(), keys.size()});
}

} // namespace riot
