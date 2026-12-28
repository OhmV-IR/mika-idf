#include "JsonRead.h"

#include <cmath>
#include <cstdint>
#include <cstdlib>

static constexpr std::string_view SPACES = " \t\r\n";

static void Skip_Spaces(std::string_view text, size_t* at) {
    while (*at < text.size() && SPACES.find(text[*at]) != std::string_view::npos) {
        (*at)++;
    }
}

// Moves past the string that starts at `at`. False if it does not end
static bool Skip_String(std::string_view text, size_t* at) {
    for (size_t i = *at + 1; i < text.size(); i++) {
        if (text[i] == '\\') {
            i++;
        } else if (text[i] == '"') {
            *at = i + 1;
            return true;
        }
    }
    return false;
}

// Moves past the value that starts at `at`. Counts the brackets instead of calling itself, so that a value of many levels
// needs no more stack
static bool Skip_Value(std::string_view text, size_t* at) {
    size_t open = 0;
    const size_t start = *at;
    while (*at < text.size()) {
        const char letter = text[*at];
        if (letter == '"') {
            if (!Skip_String(text, at)) {
                return false;
            }
        } else if (letter == '{' || letter == '[') {
            open++;
            (*at)++;
            continue;
        } else if (letter == '}' || letter == ']') {
            if (open == 0) {
                return *at > start;  // The end of what the value is in
            }
            open--;
            (*at)++;
        } else if (open == 0 && (letter == ',' || SPACES.find(letter) != std::string_view::npos)) {
            return *at > start;
        } else {
            (*at)++;
            continue;
        }
        if (open == 0) {
            return true;
        }
    }
    return false;  // Cut off. A number at the very end of the text has nothing after it either, but is no whole answer
}

// Calls `use` with each member of an object, or with an empty name for each value of an array
static bool Each(std::string_view text, char opens, char closes,
                 const std::function<bool(std::string_view name, std::string_view value)>& use) {
    size_t at = 0;
    Skip_Spaces(text, &at);
    if (at >= text.size() || text[at] != opens) {
        return false;
    }
    at++;
    Skip_Spaces(text, &at);
    if (at < text.size() && text[at] == closes) {
        return true;
    }
    while (at < text.size()) {
        std::string_view name;
        if (opens == '{') {
            const size_t start = at;
            if (text[at] != '"' || !Skip_String(text, &at)) {
                return false;
            }
            name = text.substr(start + 1, at - start - 2);
            Skip_Spaces(text, &at);
            if (at >= text.size() || text[at] != ':') {
                return false;
            }
            at++;
            Skip_Spaces(text, &at);
        }
        const size_t start = at;
        if (!Skip_Value(text, &at)) {
            return false;
        }
        if (!use(name, text.substr(start, at - start))) {
            return true;
        }
        Skip_Spaces(text, &at);
        if (at >= text.size() || text[at] != ',') {
            return at < text.size() && text[at] == closes;
        }
        at++;
        Skip_Spaces(text, &at);
    }
    return false;
}

bool Json_Member(std::string_view object, std::string_view name, std::string_view* value) {
    bool found = false;
    Each(object, '{', '}', [&](std::string_view member, std::string_view its_value) {
        if (member != name) {
            return true;
        }
        *value = its_value;
        found = true;
        return false;
    });
    return found;
}

bool Json_Each(std::string_view array, const std::function<bool(std::string_view value)>& use) {
    return Each(array, '[', ']', [&use](std::string_view, std::string_view value) { return use(value); });
}

// ---- Strings ----

static void Append(uint32_t code, std::string* text) {
    if (code < 0x80) {
        *text += static_cast<char>(code);
        return;
    }
    const int more = code < 0x800 ? 1 : code < 0x10000 ? 2 : 3;
    static constexpr uint8_t FIRST[] = {0, 0xC0, 0xE0, 0xF0};
    *text += static_cast<char>(FIRST[more] | (code >> (6 * more)));
    for (int i = more - 1; i >= 0; i--) {
        *text += static_cast<char>(0x80 | ((code >> (6 * i)) & 0x3F));
    }
}

// The four digits at `at`. False if they are not there
static bool Read_Hex(std::string_view text, size_t at, uint32_t* code) {
    if (at + 4 > text.size()) {
        return false;
    }
    *code = 0;
    for (const char letter : text.substr(at, 4)) {
        const int digit = letter >= '0' && letter <= '9'   ? letter - '0'
                          : letter >= 'a' && letter <= 'f' ? letter - 'a' + 10
                          : letter >= 'A' && letter <= 'F' ? letter - 'A' + 10
                                                           : -1;
        if (digit < 0) {
            return false;
        }
        *code = *code * 16 + static_cast<uint32_t>(digit);
    }
    return true;
}

// The character of \uXXXX, whose digits start at `at`, which moves past it. Two of them can be one character
static bool Read_Escape(std::string_view text, size_t* at, uint32_t* code) {
    if (!Read_Hex(text, *at, code)) {
        return false;
    }
    *at += 4;
    uint32_t second = 0;
    if (*code >= 0xD800 && *code < 0xDC00 && text.substr(*at, 2) == "\\u" && Read_Hex(text, *at + 2, &second) &&
        second >= 0xDC00 && second < 0xE000) {
        *code = 0x10000 + ((*code - 0xD800) << 10) + (second - 0xDC00);
        *at += 6;
    } else if (*code >= 0xD800 && *code < 0xE000) {
        *code = 0xFFFD;  // Half a character
    }
    return true;
}

bool Json_Text(std::string_view value, std::string* text) {
    if (value.size() < 2 || value.front() != '"' || value.back() != '"') {
        return false;
    }
    const std::string_view inside = value.substr(1, value.size() - 2);
    std::string read;
    size_t at = 0;
    while (at < inside.size()) {
        uint32_t code = 0;
        const char letter = inside[at++];
        if (letter != '\\') {
            read += static_cast<unsigned char>(letter) < ' ' ? ' ' : letter;
            continue;
        }
        if (at >= inside.size()) {
            return false;
        }
        const char escaped = inside[at++];
        switch (escaped) {
            case '"':
            case '\\':
            case '/':
                read += escaped;
                break;
            case 'b':
            case 'f':
            case 'n':
            case 'r':
            case 't':
                read += ' ';
                break;
            case 'u':
                if (!Read_Escape(inside, &at, &code)) {
                    return false;
                }
                Append(code < ' ' ? ' ' : code, &read);
                break;
            default:
                return false;
        }
    }
    *text = std::move(read);
    return true;
}

bool Json_Number(std::string_view value, double* number) {
    char copy[40];  // strtod needs an end. No number that matters is longer
    if (value.empty() || value.size() >= sizeof(copy) || (value[0] != '-' && (value[0] < '0' || value[0] > '9'))) {
        return false;
    }
    value.copy(copy, value.size());
    copy[value.size()] = '\0';
    char* end = nullptr;
    const double read = std::strtod(copy, &end);
    if (*end != '\0' || !std::isfinite(read)) {
        return false;
    }
    *number = read;
    return true;
}
