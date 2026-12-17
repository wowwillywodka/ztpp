#pragma once
#include <string>

namespace uiLang {
bool russian();
const char* tr(const char* english);
void load();
bool toggle();
bool rememberRom(const std::string& path);
}
