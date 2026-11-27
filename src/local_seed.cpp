#include "riot/local_seed.hpp"

#include <stdexcept>

namespace riot {
namespace {
bool high_surrogate(char16_t unit) {
    return unit >= 0xd800 && unit <= 0xdbff;
}

bool low_surrogate(char16_t unit) {
    return unit >= 0xdc00 && unit <= 0xdfff;
}

void append_escape(std::u16string& json, char16_t unit) {
    constexpr std::u16string_view digits = u"0123456789abcdef";
    json += u"\\u";
    for (int shift : {12, 8, 4, 0}) {
        json += digits[(unit >> shift) & 15];
    }
}

// Match well-formed JSON.stringify, including lone surrogate escaping and the five short control escapes.
void append_string(std::u16string& json, std::u16string_view value) {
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
            if (high_surrogate(unit) && i + 1 < value.size() && low_surrogate(value[i + 1])) {
                json += unit;
                json += value[++i];
            } else if (unit < 32 || high_surrogate(unit) || low_surrogate(unit)) {
                append_escape(json, unit);
            } else {
                json += unit;
            }
        }
    }
    json += u'"';
}

std::u16string serialize_keys(std::span<const SeedKey> keys) {
    std::u16string json = u"[";
    for (const auto& key : keys) {
        if (json.size() > 1) {
            json += u',';
        }
        if (const auto* text = std::get_if<std::u16string_view>(&key)) {
            append_string(json, *text);
        } else {
            constexpr std::int64_t max_safe_integer = 9007199254740991;
            const auto index = std::get<std::int64_t>(key);
            if (index < -max_safe_integer || index > max_safe_integer) {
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

std::u16string mount_id(std::u16string_view module, std::u16string_view socket) {
    const SeedKey keys[]{module, socket};
    return serialize_keys(keys);
}

std::uint32_t local_seed(std::uint32_t seed, std::span<const SeedKey> keys) {
    const auto json = serialize_keys(keys);
    for (std::size_t i = 0; i < json.size(); ++i) {
        // for...of advances a full code point; charCodeAt(0) contributes only its first unit.
        seed = (seed ^ json[i]) * 16777619u;
        if (high_surrogate(json[i]) && i + 1 < json.size() && low_surrogate(json[i + 1])) {
            ++i;
        }
    }
    return seed;
}

std::uint32_t local_seed(std::uint32_t seed, std::initializer_list<SeedKey> keys) {
    return local_seed(seed, std::span{keys.begin(), keys.size()});
}

} // namespace riot
