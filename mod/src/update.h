#pragma once
#include <string>

namespace shmp {

// test build only. gets the newest test build and loads it in place of this one.
// true when another build took over, then this one must stay idle.
bool runNewerBuild();

} // namespace shmp
