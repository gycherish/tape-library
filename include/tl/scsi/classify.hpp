#pragma once

#include <cstdint>

#include "tl/error.hpp"
#include "tl/scsi/sense.hpp"

namespace tl::scsi {

/// Classify a completed SCSI command outcome into the library error code.
/// Pure and hardware-free: it reads the status byte and, for a CHECK CONDITION,
/// the parsed sense. GOOD/CONDITION MET and informational sense (NO SENSE,
/// RECOVERED ERROR, BLANK CHECK/EOD, COMPLETED) classify as success; the device
/// layer consumes informational conditions (filemark, EOM, EOD) as result
/// fields rather than errors. This is the seam sense.hpp defers the error
/// judgement to.
error_code classify(std::uint8_t status, const sense_data& sense) noexcept;

} // namespace tl::scsi
