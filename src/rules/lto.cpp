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
    barcode_suffix_rule{.suffix = "L1", .generation = {tape_family::lto, 1}},
    barcode_suffix_rule{.suffix = "L2", .generation = {tape_family::lto, 2}},
    barcode_suffix_rule{.suffix = "L3", .generation = {tape_family::lto, 3}},
    barcode_suffix_rule{.suffix = "L4", .generation = {tape_family::lto, 4}},
    barcode_suffix_rule{.suffix = "L5", .generation = {tape_family::lto, 5}},
    barcode_suffix_rule{.suffix = "L6", .generation = {tape_family::lto, 6}},
    barcode_suffix_rule{.suffix = "L7", .generation = {tape_family::lto, 7}},
    barcode_suffix_rule{.suffix = "L8", .generation = {tape_family::lto, 8}},
    barcode_suffix_rule{.suffix = "L9", .generation = {tape_family::lto, 9}},
    barcode_suffix_rule{.suffix = "LA", .generation = {tape_family::lto, 10}},
    barcode_suffix_rule{.suffix = "M8", .generation = {tape_family::lto, 8}},
    barcode_suffix_rule{.suffix = "LT", .generation = {tape_family::lto, 3}, .is_worm = true},
    barcode_suffix_rule{.suffix = "LU", .generation = {tape_family::lto, 4}, .is_worm = true},
    barcode_suffix_rule{.suffix = "LV", .generation = {tape_family::lto, 5}, .is_worm = true},
    barcode_suffix_rule{.suffix = "LW", .generation = {tape_family::lto, 6}, .is_worm = true},
    barcode_suffix_rule{.suffix = "LX", .generation = {tape_family::lto, 7}, .is_worm = true},
    barcode_suffix_rule{.suffix = "LY", .generation = {tape_family::lto, 8}, .is_worm = true},
    barcode_suffix_rule{.suffix = "LZ", .generation = {tape_family::lto, 9}, .is_worm = true},
    barcode_suffix_rule{.suffix = "LH", .generation = {tape_family::lto, 10}, .is_worm = true},
};

/// LTO density codes (T10-registered). 0x5D is an LTO-8 drive writing an LTO-7
/// (Type M / M8) cartridge at 9 TB; it maps to the LTO-8 format like 0x5E.
inline constexpr std::array density_rules{
    density_rule{.code = 0x40, .generation = {tape_family::lto, 1}},
    density_rule{.code = 0x42, .generation = {tape_family::lto, 2}},
    density_rule{.code = 0x44, .generation = {tape_family::lto, 3}},
    density_rule{.code = 0x46, .generation = {tape_family::lto, 4}},
    density_rule{.code = 0x58, .generation = {tape_family::lto, 5}},
    density_rule{.code = 0x5A, .generation = {tape_family::lto, 6}},
    density_rule{.code = 0x5C, .generation = {tape_family::lto, 7}},
    density_rule{.code = 0x5D, .generation = {tape_family::lto, 8}}, // M8
    density_rule{.code = 0x5E, .generation = {tape_family::lto, 8}},
    density_rule{.code = 0x60, .generation = {tape_family::lto, 9}},
};

} // namespace

std::span<const barcode_prefix_rule> lto_barcode_prefix_rules() noexcept {
    return prefix_rules;
}

std::span<const barcode_suffix_rule> lto_barcode_suffix_rules() noexcept {
    return suffix_rules;
}

std::span<const density_rule> lto_density_rules() noexcept {
    return density_rules;
}

} // namespace tl::rules
