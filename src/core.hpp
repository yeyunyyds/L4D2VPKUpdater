#pragma once
#include <filesystem>
#include <json.hpp>
#include <miniz.h>
#include <set>
namespace fs = std::filesystem;
using std::string;
using Json = nlohmann::json;
using Files = std::map<string, string>;
void check(bool, const string &);
Json parse(const string &);
string fold(string);
string pathName(string, bool local = true);
string version(string);
string textVersion(string);
bool newer(string, string);
string addonVersion(string);
Files checksums(string);
struct Config {
  string changelog;
  string name, id, main, source, checksum;
  bool text = false, addon = false, rollback = true, stop = false;
  Files files;
  std::vector<string> wait;
  explicit Config(const Json &);
};
bool overlap(const Files &, const Files &);
class Archive {
  FILE *file;
  mz_zip_archive zip{};
  std::map<string, unsigned> index;

public:
  explicit Archive(const fs::path &);
  ~Archive();
  Archive(const Archive &) = delete;
  Archive &operator=(const Archive &) = delete;
  string read(const string &, size_t limit = 256u << 20);
  void extract(const string &, const fs::path &);
  Files expand(const Config &) const;
};
