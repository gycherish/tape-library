#pragma once

#include <span>
#include <string_view>

#include "tl/types.hpp"

namespace tl::rules {

/// Tape facts inferred from rules.
struct tape_rule_result {
    tape_type type{tape_type::unknown};
    lto_gen supported_lto{lto_gen::unknown};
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
    lto_gen supported_lto{lto_gen::unknown};
    bool is_worm{};
};

/// Vendor-scoped drive product rule. Product identification is a vendor string,
/// so these rules must stay vendor-scoped and source-backed.
struct drive_product_rule {
    std::string_view vendor_contains;
    std::string_view product_token;
    lto_gen supported_lto{lto_gen::unknown};
};

/// Infer tape facts from barcode rules. This reads the external label only; it
/// does not physically verify the cartridge.
tape_rule_result infer_tape_from_barcode(std::string_view barcode);

/// Infer drive generation from vendor-scoped INQUIRY product-string rules. This
/// is a best-effort fallback, not a standards-based capability report.
lto_gen infer_drive_lto_from_product(std::string_view vendor, std::string_view product);

/// Common LTO barcode rule provider.
std::span<const barcode_prefix_rule> lto_barcode_prefix_rules() noexcept;
std::span<const barcode_suffix_rule> lto_barcode_suffix_rules() noexcept;

/// IBM INQUIRY product rule provider.
std::span<const drive_product_rule> ibm_drive_product_rules() noexcept;

} // namespace tl::rules
