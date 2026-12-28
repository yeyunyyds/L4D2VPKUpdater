#pragma once
#include "core.hpp"
#include <fstream>
#include <windows.h>
extern fs::path root, home;
inline std::wstring wide(const string &s) { return fs::u8path(s).wstring(); }
fs::path local(const string &);
string load(const fs::path &);
string digest(const fs::path &);
void save(const fs::path &, const string &);
string installedVersion(const fs::path &, bool text);
string remote(Archive &, const Config &);
bool idle(const std::vector<string> &);
bool confirm(const string &);
int recover();
int install(const Config &, const fs::path &, const string &, const string &,
            const fs::path &, const string &);
