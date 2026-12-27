//   lhs_tests --list          every test's name
//   lhs_tests <name> <dir>    runs one, with <dir> as its folder. 0: passed, 1: failed, 2: no such test
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "test.h"

namespace test {
namespace {
int g_failed = 0, g_checked = 0;
std::string g_dir;

void Print(const char *tag, const char *fmt, va_list ap) {
  printf("%-6s ", tag);
  vprintf(fmt, ap);
  printf("\n");
  fflush(stdout);
}
}  // namespace

bool Check(bool ok, const char *what, ...) {
  va_list ap;
  va_start(ap, what);
  Print(ok ? "ok" : "FAILED", what, ap);
  va_end(ap);
  g_checked++;
  g_failed += !ok;
  return ok;
}

void KnownLimit(bool ok, const char *what, ...) {
  va_list ap;
  va_start(ap, what);
  Print(ok ? "works" : "limit", what, ap);
  va_end(ap);
}

void Note(const char *what, ...) {
  va_list ap;
  va_start(ap, what);
  Print("", what, ap);
  va_end(ap);
}

const std::string &Dir() { return g_dir; }
}  // namespace test

int main(int argc, char **argv) {
  std::vector<test::Case> all;
  for (auto group : {test::AlignmentTests, test::DriverTests, test::PoseTests, test::RecordingTests, test::OpenhouseLinkTests, test::HeadsetTests, test::ReaderTests, test::TrackingViewTests})
    for (auto &c : group()) all.push_back(std::move(c));
  if (argc == 2 && !strcmp(argv[1], "--list")) {
    for (auto &c : all) printf("%s\n", c.name.c_str());
    return 0;
  }
  if (argc != 3) {
    fprintf(stderr, "usage: lhs_tests --list | lhs_tests <name> <dir>\n");
    return 2;
  }
  for (auto &c : all) {
    if (c.name != argv[1]) continue;
    test::g_dir = argv[2];
    c.run();
    if (!test::g_checked) test::Check(false, "the test checked nothing");
    return test::g_failed != 0;
  }
  fprintf(stderr, "no test called %s\n", argv[1]);
  return 2;
}
