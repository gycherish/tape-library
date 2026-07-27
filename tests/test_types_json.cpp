#include <catch2/catch_test_macros.hpp>
#include <nlohmann/json.hpp>

#include "tl/types.hpp"

namespace {

template <typename Type>
void check_json_roundtrip(const Type& value, const nlohmann::json& expected) {
    const nlohmann::json encoded = value;
    CHECK(encoded == expected);

    const Type decoded = encoded.get<Type>();
    CHECK(nlohmann::json(decoded) == expected);
}

} // namespace

TEST_CASE("tape generation JSON uses canonical family and generation names", "[json]") {
    check_json_roundtrip(tl::tape_generation{.family = tl::tape_family::lto, .number = 8},
        {{"family", "lto"}, {"gen", "LTO-8"}});
    check_json_roundtrip(tl::tape_generation{}, {{"family", "unknown"}, {"gen", "unknown"}});
}

TEST_CASE("slot information JSON preserves type number and tape", "[json]") {
    const tl::slot_info slot{.num = 3, .type = tl::slot_type::mail, .tape_barcode = "VOL001L8"};

    check_json_roundtrip(slot, {{"type", "mail"}, {"num", 3}, {"tape", "VOL001L8"}});
}

TEST_CASE("tape capacity JSON names byte-valued fields explicitly", "[json]") {
    const tl::tape_capacity capacity{.total = 1'000, .remaining = 250};

    check_json_roundtrip(capacity, {{"totalBytes", 1'000}, {"remainingBytes", 250}});
}

TEST_CASE("tape information JSON preserves populated optional values", "[json]") {
    const tl::tape_info tape{
        .barcode = "VOL001L8",
        .type = tl::tape_type::data,
        .generation = {.family = tl::tape_family::lto, .number = 8},
        .is_worm = true,
        .capacity = tl::tape_capacity{.total = 1'000, .remaining = 250},
        .used = 750,
    };

    check_json_roundtrip(tape,
        {{"barcode", "VOL001L8"},
            {"type", "data"},
            {"gen", {{"family", "lto"}, {"gen", "LTO-8"}}},
            {"worm", true},
            {"capacity", {{"totalBytes", 1'000}, {"remainingBytes", 250}}},
            {"usedBytes", 750}});
}

TEST_CASE("tape information JSON represents missing optional values as null", "[json]") {
    const tl::tape_info tape{.barcode = "CLN001CU", .type = tl::tape_type::clean};

    check_json_roundtrip(tape,
        {{"barcode", "CLN001CU"},
            {"type", "clean"},
            {"gen", {{"family", "unknown"}, {"gen", "unknown"}}},
            {"worm", false},
            {"capacity", nullptr},
            {"usedBytes", nullptr}});
}

TEST_CASE("MAM information JSON round-trips all fields", "[json]") {
    const tl::mam_info info{
        .serial = "TAPE001",
        .manufacturer = "IBM",
        .manufacture_date = "20260727",
        .load_count = 9,
    };

    check_json_roundtrip(info,
        {{"serial", "TAPE001"},
            {"manufacturer", "IBM"},
            {"manufactureDate", "20260727"},
            {"loadCount", 9}});
}

TEST_CASE("SCSI identity JSON round-trips all fields", "[json]") {
    const tl::scsi_id id{
        .vendor = "IBM", .product = "ULT3580-TD8", .revision = "Q6Q1", .serial = "DRV001"};

    check_json_roundtrip(id,
        {{"vendor", "IBM"}, {"product", "ULT3580-TD8"}, {"revision", "Q6Q1"}, {"serial", "DRV001"}});
}

TEST_CASE("drive information JSON round-trips nested identity and generation", "[json]") {
    const tl::drive_info drive{
        .path = "/dev/sg4",
        .id = {.vendor = "IBM", .product = "ULT3580-TD8", .revision = "Q6Q1", .serial = "DRV001"},
        .num = 0,
        .generation = {.family = tl::tape_family::lto, .number = 8},
        .tape_barcode = "VOL001L8",
    };

    check_json_roundtrip(drive,
        {{"path", "/dev/sg4"},
            {"id", nlohmann::json(drive.id)},
            {"num", 0},
            {"gen", {{"family", "lto"}, {"gen", "LTO-8"}}},
            {"tape", "VOL001L8"}});
}

TEST_CASE("library topology JSON round-trips nested collections", "[json]") {
    const tl::drive_info drive{
        .path = "/dev/sg4",
        .id = {.vendor = "IBM", .product = "ULT3580-TD8", .revision = "Q6Q1", .serial = "DRV001"},
        .num = 0,
        .generation = {.family = tl::tape_family::lto, .number = 8},
        .tape_barcode = "VOL001L8",
    };
    const tl::tape_info tape{
        .barcode = "VOL001L8",
        .type = tl::tape_type::data,
        .generation = {.family = tl::tape_family::lto, .number = 8},
    };
    const tl::slot_info slot{.num = 1, .type = tl::slot_type::data, .tape_barcode = "VOL001L8"};
    const tl::library_info library{
        .path = "/dev/sg3",
        .id = {.vendor = "IBM", .product = "03584L32", .revision = "A001", .serial = "LIB001"},
        .drives = {drive},
        .tapes = {tape},
        .slots = {slot},
    };
    const nlohmann::json expected = {
        {"path", "/dev/sg3"},
        {"id", nlohmann::json(library.id)},
        {"drives", nlohmann::json::array({nlohmann::json(drive)})},
        {"tapes", nlohmann::json::array({nlohmann::json(tape)})},
        {"slots", nlohmann::json::array({nlohmann::json(slot)})},
    };

    check_json_roundtrip(library, expected);
    check_json_roundtrip(tl::library_infos{library}, nlohmann::json::array({expected}));
}
