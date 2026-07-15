#pragma once

#include <cstdint>
#include <span>
#include <string_view>

#include "tl/types.hpp"

namespace tl::rules {

// Internal rule tables. These are implementation details of the rules engine,
// not part of the public API in rules.hpp: only the engine (rules.cpp), the
// tables (tables.cpp) and white-box tests include this header.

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

// The combined rule tables across every tape family (defined in tables.cpp).
// Adding a family only adds rows there; the engine consumes these views.
std::span<const barcode_prefix_rule> all_barcode_prefix_rules() noexcept;
std::span<const barcode_suffix_rule> all_barcode_suffix_rules() noexcept;
std::span<const drive_product_rule> all_drive_product_rules() noexcept;
std::span<const density_rule> all_density_rules() noexcept;

} // namespace tl::rules
