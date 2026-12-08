#pragma once
// Minimal replacement for the console used by expand-ragemp-v2's loader.
// The injection code below was written against that console; here every line
// goes to the Astra session log with an [inject] prefix.
#include <string>
#include "log.h"

class ExpandConsole {
public:
    ExpandConsole& operator<<(const std::string& value) {
        logging::Write(logging::Level::Trace, "[inject] " + value);
        return *this;
    }
    ExpandConsole& operator<<(const char* value) {
        if (value && *value) logging::Write(logging::Level::Trace, std::string("[inject] ") + value);
        return *this;
    }
    void tick_title() {}
};

inline ExpandConsole console;