#include "agr/editor/Gettext.hpp"

#include <algorithm>

namespace agr::editor {

namespace {
std::string quotedField(std::string_view text) {
    std::string out = "\"";
    for (const unsigned char ch : text) {
        switch (ch) {
            case '\\': out += "\\\\"; break;
            case '"': out += "\\\""; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (ch < 32) {
                    out += "\\0";
                    out += static_cast<char>('0' + ch / 8);
                    out += static_cast<char>('0' + ch % 8);
                } else out += static_cast<char>(ch);
        }
    }
    return out + '"';
}
} // namespace

std::string gettextCatalog(const Localization& table, bool asTemplate) {
    std::string out = "msgid \"\"\nmsgstr \"\"\n"
                      "\"Project-Id-Version: AGR ENGINE\\n\"\n"
                      "\"MIME-Version: 1.0\\n\"\n"
                      "\"Content-Type: text/plain; charset=UTF-8\\n\"\n"
                      "\"Content-Transfer-Encoding: 8bit\\n\"\n";
    const auto& langs = table.languages();
    const auto column = static_cast<usize>(std::find(langs.begin(), langs.end(), table.language()) - langs.begin());
    if (!asTemplate && column < langs.size() && table.language().find_first_of("\r\n") == std::string::npos)
        out += quotedField("Language: " + table.language() + "\n") + "\n";
    for (usize i = 0; i < table.keys().size(); ++i) {
        const auto& key = table.keys()[i];
        const auto& source = table.cell(i, 0);
        out += "\nmsgctxt " + quotedField(key);
        out += "\nmsgid " + quotedField(source.empty() ? key : source);
        out += "\nmsgstr " + (asTemplate ? std::string("\"\"") : quotedField(table.cell(i, column))) + "\n";
    }
    return out;
}

} // namespace agr::editor
