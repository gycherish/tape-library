#include "media.hpp"

#include <array>
#include <span>

namespace tl::rules {
namespace {

/// IBM INQUIRY product rules. Product identification is a vendor-defined
/// string, so these rules are intentionally scoped to IBM vendor strings.
/// Public source currently used to verify these product forms: IBM TS4500 LTO
/// specifications,
/// https://www.ibm.com/docs/en/ts4500-tape-library?topic=performance-lto-specifications
inline constexpr std::array product_rules{
    drive_product_rule{.vendor_contains = "IBM", .product_token = "TD1", .generation = {tape_family::lto, 1}},
    drive_product_rule{.vendor_contains = "IBM", .product_token = "TD2", .generation = {tape_family::lto, 2}},
    drive_product_rule{.vendor_contains = "IBM", .product_token = "TD3", .generation = {tape_family::lto, 3}},
    drive_product_rule{.vendor_contains = "IBM", .product_token = "TD4", .generation = {tape_family::lto, 4}},
    drive_product_rule{.vendor_contains = "IBM", .product_token = "TD5", .generation = {tape_family::lto, 5}},
    drive_product_rule{.vendor_contains = "IBM", .product_token = "TD6", .generation = {tape_family::lto, 6}},
    drive_product_rule{.vendor_contains = "IBM", .product_token = "TD7", .generation = {tape_family::lto, 7}},
    drive_product_rule{.vendor_contains = "IBM", .product_token = "TD8", .generation = {tape_family::lto, 8}},
    drive_product_rule{.vendor_contains = "IBM", .product_token = "TD9", .generation = {tape_family::lto, 9}},
    drive_product_rule{.vendor_contains = "IBM", .product_token = "TD10", .generation = {tape_family::lto, 10}},
};

} // namespace

std::span<const drive_product_rule> ibm_drive_product_rules() noexcept {
    return product_rules;
}

} // namespace tl::rules
