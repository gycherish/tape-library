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
        case error_code::unknown: 
        default: return "unknown error";
        }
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
