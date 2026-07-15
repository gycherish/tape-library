#include "media.hpp"

#include <array>
#include <span>

namespace tl::rules {
namespace {

// StorageTek T10000 rules. Generations A..D map to ordinals 1..4.

/// Barcode suffix. Source: mhvtl library_contents convention ("TA" = T10000+);
/// real StorageTek label conventions to be verified. Carries no generation, so
/// only the family is known from the label.
inline constexpr std::array suffix_rules{
    barcode_suffix_rule{.suffix = "TA", .generation = {tape_family::t10000, 0}},
};

/// Vendor-scoped drive product rules. StorageTek/Oracle report vendor "STK".
inline constexpr std::array product_rules{
    drive_product_rule{.vendor_contains = "STK", .product_token = "T10000A", .generation = {tape_family::t10000, 1}},
    drive_product_rule{.vendor_contains = "STK", .product_token = "T10000B", .generation = {tape_family::t10000, 2}},
    drive_product_rule{.vendor_contains = "STK", .product_token = "T10000C", .generation = {tape_family::t10000, 3}},
    drive_product_rule{.vendor_contains = "STK", .product_token = "T10000D", .generation = {tape_family::t10000, 4}},
};

/// Density codes (T10-registered), confirmed on a T10000B drive via REPORT
/// DENSITY SUPPORT (0x4A "T1 - 500 GB", 0x4B "T1 - 1000 GB"). C/D to be added
/// once their codes are confirmed.
inline constexpr std::array density_rules{
    density_rule{.code = 0x4A, .generation = {tape_family::t10000, 1}},
    density_rule{.code = 0x4B, .generation = {tape_family::t10000, 2}},
};

} // namespace

std::span<const barcode_suffix_rule> t10000_barcode_suffix_rules() noexcept {
    return suffix_rules;
}

std::span<const drive_product_rule> t10000_drive_product_rules() noexcept {
    return product_rules;
}

std::span<const density_rule> t10000_density_rules() noexcept {
    return density_rules;
}

} // namespace tl::rules
