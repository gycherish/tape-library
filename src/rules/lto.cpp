#include "media.hpp"

#include <array>
#include <span>

namespace tl::rules {
namespace {

/// LTO barcode prefix rules. These classify label families before interpreting
/// the media identifier suffix. Public source currently used to verify these
/// identifiers: IBM LTO bar code labels,
/// https://www.ibm.com/docs/en/dtl/2.11.3?topic=media-lto-bar-code-labels
inline constexpr std::array prefix_rules{
    barcode_prefix_rule{.prefix = "CLN", .type = tape_type::clean},
};

/// LTO barcode suffix rules. These report what the external barcode
/// label declares; they do not prove the cartridge's physical identity. The
/// rules are treated as LTO ecosystem rules; IBM's public LTO barcode label
/// documentation above is the current source used to verify this table.
inline constexpr std::array suffix_rules{
    barcode_suffix_rule{.suffix = "L1", .supported_lto = lto_gen::lto1},
    barcode_suffix_rule{.suffix = "L2", .supported_lto = lto_gen::lto2},
    barcode_suffix_rule{.suffix = "L3", .supported_lto = lto_gen::lto3},
    barcode_suffix_rule{.suffix = "L4", .supported_lto = lto_gen::lto4},
    barcode_suffix_rule{.suffix = "L5", .supported_lto = lto_gen::lto5},
    barcode_suffix_rule{.suffix = "L6", .supported_lto = lto_gen::lto6},
    barcode_suffix_rule{.suffix = "L7", .supported_lto = lto_gen::lto7},
    barcode_suffix_rule{.suffix = "L8", .supported_lto = lto_gen::lto8},
    barcode_suffix_rule{.suffix = "L9", .supported_lto = lto_gen::lto9},
    barcode_suffix_rule{.suffix = "LA", .supported_lto = lto_gen::lto10},
    barcode_suffix_rule{.suffix = "M8", .supported_lto = lto_gen::lto8},
    barcode_suffix_rule{.suffix = "LT", .supported_lto = lto_gen::lto3, .is_worm = true},
    barcode_suffix_rule{.suffix = "LU", .supported_lto = lto_gen::lto4, .is_worm = true},
    barcode_suffix_rule{.suffix = "LV", .supported_lto = lto_gen::lto5, .is_worm = true},
    barcode_suffix_rule{.suffix = "LW", .supported_lto = lto_gen::lto6, .is_worm = true},
    barcode_suffix_rule{.suffix = "LX", .supported_lto = lto_gen::lto7, .is_worm = true},
    barcode_suffix_rule{.suffix = "LY", .supported_lto = lto_gen::lto8, .is_worm = true},
    barcode_suffix_rule{.suffix = "LZ", .supported_lto = lto_gen::lto9, .is_worm = true},
    barcode_suffix_rule{.suffix = "LH", .supported_lto = lto_gen::lto10, .is_worm = true},
};

} // namespace

std::span<const barcode_prefix_rule> lto_barcode_prefix_rules() noexcept {
    return prefix_rules;
}

std::span<const barcode_suffix_rule> lto_barcode_suffix_rules() noexcept {
    return suffix_rules;
}

} // namespace tl::rules
