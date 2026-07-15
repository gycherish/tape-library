#pragma once

#include <cstdint>
#include <string_view>

#include "tl/types.hpp"

namespace tl::rules {

/// Tape facts inferred from a barcode label. This reads the external label
/// only; it does not physically verify the cartridge.
struct tape_rule_result {
    tape_type type{tape_type::unknown};
    tape_generation generation;
    bool is_worm{};
};

/// Infer tape facts from its barcode.
tape_rule_result infer_tape_from_barcode(std::string_view barcode);

/// Infer a drive's generation from its INQUIRY vendor/product strings. A
/// best-effort fallback, not a standards-based capability report.
tape_generation infer_drive_generation_from_product(
    std::string_view vendor, std::string_view product);

/// Map a MODE SENSE / REPORT DENSITY SUPPORT density code to its generation.
/// This is the standards-based primary classifier; unknown codes yield a
/// default (family unknown) generation.
tape_generation density_to_generation(std::uint8_t density);

} // namespace tl::rules
