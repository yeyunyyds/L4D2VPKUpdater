#pragma once
#include "core.hpp"
#include <fstream>
#include <functional>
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
struct RolledBack : std::runtime_error {
  using std::runtime_error::runtime_error;
};
void stage(const wchar_t *);
using VerifiedPackage = std::function<Archive &()>;
int install(const Config &, const VerifiedPackage &, const string &,
            const fs::path &, const string &);
