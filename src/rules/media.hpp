#pragma once

#include <cstdint>
#include <span>
#include <string_view>

#include "tl/types.hpp"

namespace tl::rules {

/// Tape facts inferred from rules.
struct tape_rule_result {
    tape_type type{tape_type::unknown};
    tape_generation generation;
    bool is_worm{};
};

/// Barcode prefix rule, e.g. cleaning cartridge label classes.
struct barcode_prefix_rule {
    std::string_view prefix;
    tape_type type{tape_type::unknown};
};

/// Barcode suffix rule, usually the final media identifier characters.
struct barcode_suffix_rule {
    std::string_view suffix;
    tape_generation generation;
    bool is_worm{};
};

/// Vendor-scoped drive product rule. Product identification is a vendor string,
/// so these rules must stay vendor-scoped and source-backed.
struct drive_product_rule {
    std::string_view vendor_contains;
    std::string_view product_token;
    tape_generation generation;
};

/// Density-code rule: a T10-registered density code and the generation it
/// denotes. The density code is the standards-based, vendor-agnostic identifier
/// of the medium format.
struct density_rule {
    std::uint8_t code{};
    tape_generation generation;
};

/// Infer tape facts from barcode rules. This reads the external label only; it
/// does not physically verify the cartridge.
tape_rule_result infer_tape_from_barcode(std::string_view barcode);

/// Infer drive generation from vendor-scoped INQUIRY product-string rules. This
/// is a best-effort fallback, not a standards-based capability report.
tape_generation infer_drive_generation_from_product(
    std::string_view vendor, std::string_view product);

/// Map a MODE SENSE / REPORT DENSITY SUPPORT density code to its generation.
/// This is the standards-based primary classifier. Unknown codes yield a
/// default (family unknown) generation.
tape_generation density_to_generation(std::uint8_t density);

/// LTO rule providers (barcode families and density codes).
std::span<const barcode_prefix_rule> lto_barcode_prefix_rules() noexcept;
std::span<const barcode_suffix_rule> lto_barcode_suffix_rules() noexcept;
std::span<const density_rule> lto_density_rules() noexcept;

/// IBM INQUIRY product rule provider (LTO drives).
std::span<const drive_product_rule> ibm_drive_product_rules() noexcept;

/// StorageTek T10000 rule providers.
std::span<const barcode_suffix_rule> t10000_barcode_suffix_rules() noexcept;
std::span<const drive_product_rule> t10000_drive_product_rules() noexcept;
std::span<const density_rule> t10000_density_rules() noexcept;

} // namespace tl::rules
