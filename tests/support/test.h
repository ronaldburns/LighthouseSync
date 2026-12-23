// A test is a function that calls Check. tests/run.py runs each one in a process of its own, many at a time.
#pragma once
#include <functional>
#include <string>
#include <vector>

namespace test {

struct Case {
  std::string name;  // "group/what", also the name of its folder
  std::function<void()> run;
};

// Something that has to hold. The test goes on after a failure, so one run shows everything that's wrong
bool Check(bool ok, const char *what, ...);
// Something known not to work yet: reported, but no failure. Once it works, make it a Check
void KnownLimit(bool ok, const char *what, ...);
// For whoever reads the log
void Note(const char *what, ...);

// An empty folder of this test's own. It's %LOCALAPPDATA% for the app's code too (isolate.h)
const std::string &Dir();

// one for each file with tests
std::vector<Case> AlignmentTests();
std::vector<Case> DriverTests();
std::vector<Case> PoseTests();
std::vector<Case> RecordingTests();
std::vector<Case> OpenhouseLinkTests();
std::vector<Case> HeadsetTests();
std::vector<Case> ReaderTests();

}  // namespace test
