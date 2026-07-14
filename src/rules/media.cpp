#include "media.hpp"

#include <algorithm>
#include <string>
#include <string_view>

namespace tl::rules {
namespace {

char ascii_upper(char ch) noexcept {
    if (ch >= 'a' && ch <= 'z') {
        return static_cast<char>(ch - 'a' + 'A');
    }
    return ch;
}

std::string to_upper(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (const char ch : text) {
        out.push_back(ascii_upper(ch));
    }
    return out;
}

bool equals_ignore_case(std::string_view lhs, std::string_view rhs) {
    return lhs.size() == rhs.size() && std::ranges::equal(lhs, rhs, {}, ascii_upper, ascii_upper);
}

bool starts_with_ignore_case(std::string_view text, std::string_view prefix) {
    return text.size() >= prefix.size()
        && equals_ignore_case(text.substr(0, prefix.size()), prefix);
}

bool contains_ignore_case(std::string_view text, std::string_view needle) {
    const std::string upper_text = to_upper(text);
    const std::string upper_needle = to_upper(needle);
    return upper_text.find(upper_needle) != std::string::npos;
}

bool is_ascii_alnum(char ch) {
    return (ch >= '0' && ch <= '9') || (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z');
}

bool contains_token_ignore_case(std::string_view text, std::string_view token) {
    if (token.empty()) {
        return false;
    }

    const std::string upper_text = to_upper(text);
    const std::string upper_token = to_upper(token);
    std::size_t pos = upper_text.find(upper_token);
    while (pos != std::string::npos) {
        const bool left_boundary = pos == 0 || !is_ascii_alnum(upper_text[pos - 1]);
        const std::size_t end = pos + upper_token.size();
        const bool right_boundary = end == upper_text.size() || !is_ascii_alnum(upper_text[end]);
        if (left_boundary && right_boundary) {
            return true;
        }
        pos = upper_text.find(upper_token, pos + 1);
    }
    return false;
}

const barcode_suffix_rule* find_barcode_suffix_rule(std::string_view barcode) {
    const auto rules = lto_barcode_suffix_rules();
    const auto found = std::ranges::find_if(rules, [&](const barcode_suffix_rule& rule) {
        return !rule.suffix.empty() && barcode.size() >= rule.suffix.size()
            && equals_ignore_case(barcode.substr(barcode.size() - rule.suffix.size()), rule.suffix);
    });
    return found == rules.end() ? nullptr : &*found;
}

tape_type infer_tape_type(std::string_view barcode) {
    const auto rules = lto_barcode_prefix_rules();
    const auto found = std::ranges::find_if(rules, [&](const barcode_prefix_rule& rule) {
        return starts_with_ignore_case(barcode, rule.prefix);
    });
    return found == rules.end() ? tape_type::data : found->type;
}

lto_gen apply_drive_product_rule(const drive_product_rule& rule, std::string_view vendor,
    std::string_view product) {
    if (!contains_ignore_case(vendor, rule.vendor_contains)) {
        return lto_gen::unknown;
    }
    if (contains_token_ignore_case(product, rule.product_token)) {
        return rule.supported_lto;
    }
    return lto_gen::unknown;
}

} // namespace

tape_rule_result infer_tape_from_barcode(std::string_view barcode) {
    tape_rule_result result;
    result.type = infer_tape_type(barcode);

    const barcode_suffix_rule* suffix_rule = find_barcode_suffix_rule(barcode);
    if (suffix_rule == nullptr) {
        return result;
    }

    result.supported_lto = suffix_rule->supported_lto;
    result.is_worm = result.type == tape_type::data && suffix_rule->is_worm;
    return result;
}

lto_gen infer_drive_lto_from_product(std::string_view vendor, std::string_view product) {
    for (const drive_product_rule& rule : ibm_drive_product_rules()) {
        const lto_gen inferred = apply_drive_product_rule(rule, vendor, product);
        if (inferred != lto_gen::unknown) {
            return inferred;
        }
    }
    return lto_gen::unknown;
}

} // namespace tl::rules
