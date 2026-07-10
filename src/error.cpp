#include "tl/error.hpp"

#include <string>

namespace tl {
namespace {

class tl_category final : public std::error_category {
public:
    const char* name() const noexcept override {
        return "tl";
    }

    std::string message(int code) const override {
        switch (static_cast<error_code>(code)) {
        case error_code::success: return "success";
        case error_code::timeout: return "operation timed out";
        case error_code::no_device: return "no such device";
        case error_code::access_denied: return "access denied";
        case error_code::device_type_mismatch: return "device type mismatch";
        case error_code::not_ready: return "device not ready";
        case error_code::no_medium: return "no medium present";
        case error_code::medium_error: return "medium error";
        case error_code::write_protected: return "medium is write protected";
        case error_code::hardware_error: return "hardware error";
        case error_code::illegal_request: return "illegal request";
        case error_code::unit_attention: return "unit attention";
        case error_code::aborted: return "command aborted";
        case error_code::busy: return "device busy";
        case error_code::reservation_conflict: return "reservation conflict";
        }
        return "unknown error";
    }
};

} // namespace

const std::error_category& error_category() noexcept {
    static tl_category category;
    return category;
}

std::error_code make_error_code(error_code code) noexcept {
    return {static_cast<int>(code), error_category()};
}

} // namespace tl
