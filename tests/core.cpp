#include "core.hpp"
#include <fstream>
#include <iostream>
static int count = 0;
static void expect(bool ok) {
  ++count;
  check(ok, "case " + std::to_string(count));
}
template <typename F> void reject(F f) {
  try {
    f();
  } catch (const std::exception &) {
    expect(true);
    return;
  }
  expect(false);
}
int main() {
  expect(version("2.1") == "2.1.0.0");
  expect(newer("1.10", "1.9.9"));
  expect(!newer("1", "1.0"));
  for (auto s : {"", "65536", "1.0.", "1.2.3.4.5", "1..2", "-1"})
    reject([&] { version(s); });
  expect(addonVersion("\"AddonInfo\" { //test\n \"addonTitle\" \"demo\" "
                      "\"addonVersion\" \"2.3\" }") == "2.3.0.0");
  reject([] { addonVersion("AddonInfo { addonVersion 1 addonVersion 2 }"); });
  reject([] { parse(R"({"a":1,"a":2})"); });
  for (auto s : {"../a", "/file", "a//b", "a:b", "C:/exe", "A\\B",
                 "VPKUpdater/config/x", "dir/NUL.txt", "file. ", "path/./b"})
    reject([&] { pathName(s); });
  auto j = parse(
      R"({"name":"Demo","workshopId":"123","files":[{"source":"x","target":"demo.exe"},{"source":"data/","target":"assets/"}]})");
  expect(textVersion("\xef\xbb\xbf" "2.0.1\r\n") == "2.0.1.0");
  expect(textVersion("2\n") == "2.0.0.0");
  for (string bad : {"", "v2", "2\n3", "2\n\n", "2.0-rc", "65536"})
    reject([&] { textVersion(bad); });
  reject([] { textVersion(string(129, '0')); });
  auto marker = j;
  marker["files"][0]["target"] = "bin/VERSION";
  marker["version"] = {{"type", "versionFile"}, {"local", "bin/VERSION"}};
  Config parsed(marker);
  expect(parsed.text && parsed.source == "x");
  marker["version"]["local"] = "assets/";
  reject([&] { Config bad(marker); });
  Config config(j);
  expect(config.main == "demo.exe" && config.rollback && !config.stop);
  expect(overlap(config.files, {{"ASSETS/icon", "x"}}));
  expect(!overlap(config.files, {{"assets2/icon", "x"}}));
  j["files"].push_back({{"source", "other"}, {"target", "Assets/sub"}});
  reject([&] { Config bad(j); });
  auto line = string(64, 'A') + "  path/file\r\n";
  expect(checksums(line).at("path/file") == string(64, 'a'));
  reject([&] { checksums(line + line); });
  mz_zip_archive writer{};
  auto file = "fixture.vpk";
  expect(mz_zip_writer_init_file(&writer, file, 0));
  for (auto name : {"x", "data/sub/file", "outside"})
    expect(
        mz_zip_writer_add_mem(&writer, name, "example", 7, MZ_NO_COMPRESSION));
  expect(mz_zip_writer_finalize_archive(&writer));
  mz_zip_writer_end(&writer);
  {
    Archive a(file);
    auto plan = a.expand(config);
    expect(plan.size() == 2 && plan.at("assets/sub/file") == "data/sub/file");
    expect(a.read("x") == "example");
    reject([&] { a.read("x", 6); });
    reject([&] { a.read("missing"); });
    a.extract("x", "fixture.out");
    expect(fs::file_size("fixture.out") == 7);
    reject([&] { a.extract("x", "fixture.out"); });
    fs::remove("fixture.out");
  }
  std::fstream stream(file, std::ios::in | std::ios::out | std::ios::binary);
  stream.seekp(31);
  stream.put('X');
  stream.close();
  reject([&] {
    Archive a(file);
    a.read("x");
  });
  reject([&] {
    Archive a(file);
    a.extract("x", "fixture.out");
  });
  fs::remove("fixture.out");
  fs::remove(file);
  std::cout << count << " checks passed\n";
}
