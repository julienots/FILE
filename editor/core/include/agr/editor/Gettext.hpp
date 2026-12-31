#pragma once
#include "agr/runtime/Localization.hpp"

namespace agr::editor {

/// UTF-8 gettext template, or a translated catalog for the selected language.
/// Each AGR key (including CLDR suffixes) is a distinct message context.
std::string gettextCatalog(const Localization& table, bool asTemplate);

} // namespace agr::editor
