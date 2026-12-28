#include "WebRequest.h"

#include <cstdio>

void Json_AppendText(PsramString* json, std::string_view text) {
    *json += '"';
    for (const char c : text) {
        if (c == '"' || c == '\\') {
            *json += '\\';
            *json += c;
        } else if (static_cast<uint8_t>(c) < 0x20) {
            char escaped[8];
            snprintf(escaped, sizeof(escaped), "\\u%04x", static_cast<unsigned>(c));
            *json += escaped;
        } else {
            *json += c;
        }
    }
    *json += '"';
}

void Json_AppendNumber(PsramString* json, uint64_t number) {
    char text[24];
    snprintf(text, sizeof(text), "%llu", static_cast<unsigned long long>(number));
    *json += text;
}

WebReply Web_Error(int status, std::string_view text) {
    WebReply reply;
    reply.status = status;
    reply.body = "{\"error\":";
    Json_AppendText(&reply.body, text);
    reply.body += '}';
    return reply;
}
