#include <cstdint>
#include <catch2/catch_test_macros.hpp>
#include "tl/error.hpp"
#include "tl/scsi/classify.hpp"
#include "tl/scsi/sense.hpp"

namespace {

// SCSI status bytes used by the cases below.
constexpr std::uint8_t status_good = 0x00;
constexpr std::uint8_t status_check_condition = 0x02;
constexpr std::uint8_t status_busy = 0x08;
constexpr std::uint8_t status_reservation_conflict = 0x18;
constexpr std::uint8_t status_task_aborted = 0x40;

/// A valid parsed sense carrying just a key (and optional ASC) for classify.
tl::scsi::sense_data sense_with(tl::scsi::sense_key key, std::uint8_t asc = 0x00) {
    tl::scsi::sense_data sense{};
    sense.valid = true;
    sense.key = key;
    sense.asc = asc;
    return sense;
}

} // namespace

TEST_CASE("non-check-condition status maps without inspecting sense", "[scsi][classify]")
{
    CHECK(tl::scsi::classify(status_good, {}) == tl::error_code::success);
    CHECK(tl::scsi::classify(status_busy, {}) == tl::error_code::busy);
    CHECK(tl::scsi::classify(status_reservation_conflict, {})
        == tl::error_code::reservation_conflict);
    CHECK(tl::scsi::classify(status_task_aborted, {}) == tl::error_code::aborted);
}

TEST_CASE("check condition maps by sense key", "[scsi][classify]")
{
    using tl::scsi::sense_key;
    using tl::error_code;

    CHECK(tl::scsi::classify(status_check_condition, sense_with(sense_key::medium_error))
        == error_code::medium_error);
    CHECK(tl::scsi::classify(status_check_condition, sense_with(sense_key::hardware_error))
        == error_code::hardware_error);
    CHECK(tl::scsi::classify(status_check_condition, sense_with(sense_key::illegal_request))
        == error_code::illegal_request);
    CHECK(tl::scsi::classify(status_check_condition, sense_with(sense_key::unit_attention))
        == error_code::unit_attention);
    CHECK(tl::scsi::classify(status_check_condition, sense_with(sense_key::data_protect))
        == error_code::write_protected);
    CHECK(tl::scsi::classify(status_check_condition, sense_with(sense_key::aborted_command))
        == error_code::aborted);
}

TEST_CASE("not ready distinguishes an empty drive by ASC", "[scsi][classify]")
{
    using tl::scsi::sense_key;
    // ASC 0x3A is MEDIUM NOT PRESENT; anything else stays a plain not-ready.
    CHECK(tl::scsi::classify(status_check_condition, sense_with(sense_key::not_ready, 0x3A))
        == tl::error_code::no_medium);
    CHECK(tl::scsi::classify(status_check_condition, sense_with(sense_key::not_ready, 0x04))
        == tl::error_code::not_ready);
}

TEST_CASE("volume overflow folds into medium error", "[scsi][classify]")
{
    CHECK(tl::scsi::classify(status_check_condition,
              sense_with(tl::scsi::sense_key::volume_overflow))
        == tl::error_code::medium_error);
}

TEST_CASE("informational sense keys are not errors", "[scsi][classify]")
{
    using tl::scsi::sense_key;
    for (const sense_key key : {sense_key::no_sense, sense_key::recovered_error,
             sense_key::blank_check, sense_key::completed}) {
        CHECK(tl::scsi::classify(status_check_condition, sense_with(key))
            == tl::error_code::success);
    }
}

TEST_CASE("check condition with unparseable sense is a hardware error", "[scsi][classify]")
{
    // valid == false: a fault was signalled but no sense structure was decoded.
    CHECK(tl::scsi::classify(status_check_condition, {}) == tl::error_code::hardware_error);
}
