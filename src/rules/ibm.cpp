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
    drive_product_rule{.vendor_contains = "IBM", .product_token = "TD1", .supported_lto = lto_gen::lto1},
    drive_product_rule{.vendor_contains = "IBM", .product_token = "TD2", .supported_lto = lto_gen::lto2},
    drive_product_rule{.vendor_contains = "IBM", .product_token = "TD3", .supported_lto = lto_gen::lto3},
    drive_product_rule{.vendor_contains = "IBM", .product_token = "TD4", .supported_lto = lto_gen::lto4},
    drive_product_rule{.vendor_contains = "IBM", .product_token = "TD5", .supported_lto = lto_gen::lto5},
    drive_product_rule{.vendor_contains = "IBM", .product_token = "TD6", .supported_lto = lto_gen::lto6},
    drive_product_rule{.vendor_contains = "IBM", .product_token = "TD7", .supported_lto = lto_gen::lto7},
    drive_product_rule{.vendor_contains = "IBM", .product_token = "TD8", .supported_lto = lto_gen::lto8},
    drive_product_rule{.vendor_contains = "IBM", .product_token = "TD9", .supported_lto = lto_gen::lto9},
    drive_product_rule{.vendor_contains = "IBM", .product_token = "TD10", .supported_lto = lto_gen::lto10},
};

} // namespace

std::span<const drive_product_rule> ibm_drive_product_rules() noexcept {
    return product_rules;
}

} // namespace tl::rules
