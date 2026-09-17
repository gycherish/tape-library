#include <cstddef>
#include <cstdint>
#include <catch2/catch_test_macros.hpp>
#include "tl/error.hpp"
#include "tl/scsi/dispatch.hpp"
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

TEST_CASE("a transfer's count comes from the sense residual when it has one", "[scsi][classify]")
{
    using tl::scsi::command_outcome;
    using tl::xfer::data_direction;
    constexpr std::size_t block = 262144;

    // GOOD: no sense, so the transport's own count stands.
    CHECK(tl::scsi::stream_transferred(command_outcome{.transferred = block}, data_direction::data_out,
              block, block)
        == block);

    // Early warning as Windows reports it: CHECK CONDITION, so the transport claims nothing moved,
    // but the sense says VALID with no residual -- the block was written.
    auto warning = sense_with(tl::scsi::sense_key::no_sense);
    warning.eom = true;
    warning.information_valid = true;
    CHECK(tl::scsi::stream_transferred(command_outcome{.transferred = 0, .sense = warning},
              data_direction::data_out, block, block)
        == block);

    // Fixed mode counts the residual in blocks: one of four left over.
    auto short_write = warning;
    short_write.information = 1;
    CHECK(tl::scsi::stream_transferred(command_outcome{.transferred = 0, .sense = short_write},
              data_direction::data_out, 4 * block, block)
        == 3 * block);

    // Variable mode counts it in bytes: a 3096-byte record read into a 4096-byte buffer.
    auto short_record = sense_with(tl::scsi::sense_key::no_sense);
    short_record.ili = true;
    short_record.information_valid = true;
    short_record.information = 1000;
    CHECK(tl::scsi::stream_transferred(command_outcome{.transferred = 0, .sense = short_record},
              data_direction::data_in, 4096, 1)
        == 3096);

    // A record longer than the buffer has a negative residual: the buffer was filled.
    auto long_record = short_record;
    long_record.information = static_cast<std::uint32_t>(-256);
    CHECK(tl::scsi::stream_transferred(command_outcome{.transferred = 0, .sense = long_record},
              data_direction::data_in, 4096, 1)
        == 4096);

    // A read that met a filemark first moved nothing: the whole request is the residual.
    auto at_filemark = sense_with(tl::scsi::sense_key::no_sense);
    at_filemark.filemark = true;
    at_filemark.information_valid = true;
    at_filemark.information = 2;
    CHECK(tl::scsi::stream_transferred(command_outcome{.transferred = 0, .sense = at_filemark},
              data_direction::data_in, 2 * block, block)
        == 0);
}

TEST_CASE("without a valid residual a warned write completed and a read keeps its count",
    "[scsi][classify]")
{
    using tl::scsi::command_outcome;
    using tl::xfer::data_direction;
    constexpr std::size_t block = 262144;

    auto warning = sense_with(tl::scsi::sense_key::no_sense);
    warning.eom = true;
    CHECK(tl::scsi::stream_transferred(command_outcome{.transferred = 0, .sense = warning},
              data_direction::data_out, block, block)
        == block);
    CHECK(tl::scsi::stream_transferred(command_outcome{.transferred = block, .sense = warning},
              data_direction::data_out, block, block)
        == block);
    CHECK(tl::scsi::stream_transferred(command_outcome{.transferred = 0, .sense = warning},
              data_direction::data_in, block, block)
        == 0);
}
