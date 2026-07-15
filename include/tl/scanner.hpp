#pragma once

#include "tl/types.hpp"
#include "tl/error.hpp"

namespace tl {

/// Scan the system once for tape libraries, resolving for each its attached
/// drives, media inventory and slots. Issues only harmless queries (INQUIRY,
/// READ ELEMENT STATUS) and triggers no mechanical motion. It reads the
/// changer's cached element status, so call changer::rescan first when tapes
/// were changed out of band. Drives are matched to their library by device
/// identifier. Only libraries with at least one supported (LTO) drive are
/// returned; other families are filtered out.
result<library_infos> scan();

} // namespace tl
