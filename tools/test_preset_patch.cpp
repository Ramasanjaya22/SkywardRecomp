// Preset patcher check: saving a preset must keep comments, unknown keys and CRLF.
#include <cassert>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

#include "ui/preset_patch.h"

int main() {
  const std::string raw_crlf =
      "; my notes\r\n"
      "# another comment\r\n"
      "PreprocessorDefinitions=FOO=1\r\n"
      "Techniques=Old@old.fx\r\n"
      "TechniqueSorting=Old@old.fx\r\n"
      "\r\n"
      "[old.fx]\r\n"
      "Gamma=1.0\r\n"
      "Unknown=keepme\r\n"
      "\r\n";

  std::vector<std::pair<std::string, std::vector<std::pair<std::string, std::string>>>> secs;
  std::vector<std::pair<std::string, std::string>> old_keys;
  old_keys.push_back(std::make_pair(std::string("Gamma"), std::string("2.5")));
  old_keys.push_back(std::make_pair(std::string("Added"), std::string("0.25")));
  secs.push_back(std::make_pair(std::string("old.fx"), old_keys));
  std::vector<std::pair<std::string, std::string>> new_keys;
  new_keys.push_back(std::make_pair(std::string("Strength"), std::string("1.5")));
  secs.push_back(std::make_pair(std::string("new.fx"), new_keys));

  const std::string out = preset_patch::patch(raw_crlf, true, "FOO=1,BAR=2", "Old@old.fx,New@new.fx",
                                              "Old@old.fx,New@new.fx", secs);

  auto has = [&](const char *needle) { return out.find(needle) != std::string::npos; };
  assert(has("; my notes"));
  assert(has("# another comment"));
  assert(has("PreprocessorDefinitions=FOO=1,BAR=2\r\n"));
  assert(has("Techniques=Old@old.fx,New@new.fx\r\n"));
  assert(has("TechniqueSorting=Old@old.fx,New@new.fx\r\n"));
  assert(has("Gamma=2.5\r\n"));
  assert(has("Unknown=keepme\r\n"));
  assert(has("Added=0.25\r\n"));
  assert(has("[new.fx]\r\nStrength=1.5\r\n"));
  assert(out.find("Gamma=1.0") == std::string::npos);

  // Every technique disabled: the key stays, its value becomes empty.
  const std::string off = preset_patch::patch(raw_crlf, true, "", "", "Old@old.fx", secs);
  assert(off.find("Techniques=\r\n") != std::string::npos);

  // A file without any header lines gets them before its first section.
  const std::string bare = "[old.fx]\r\nGamma=1.0\r\n";
  const std::string bare_out = preset_patch::patch(bare, true, "", "Old@old.fx", "", secs);
  assert(bare_out.find("Techniques=Old@old.fx\r\n[old.fx]") != std::string::npos);
  assert(bare_out.find("Gamma=2.5\r\n") != std::string::npos);

  // Shader defaults arrive as C literals; presets need plain INI values.
  assert(preset_patch::normalize_default("float3(1, 2, 3)") == "1,2,3");
  assert(preset_patch::normalize_default("float4(1.0f, 0.5f, 0.0f, 1.0f)") == "1.0,0.5,0.0,1.0");
  assert(preset_patch::normalize_default("true") == "1");
  assert(preset_patch::normalize_default("false") == "0");
  assert(preset_patch::normalize_default("0.5f") == "0.5");
  assert(preset_patch::normalize_default("2") == "2");

  std::printf("preset patcher: comments, unknown keys, edits and new sections all survive\n");
  return 0;
}
