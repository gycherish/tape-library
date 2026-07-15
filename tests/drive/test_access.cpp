#include <cstdint>
#include <catch2/catch_test_macros.hpp>

#include "tl/drive.hpp"

namespace {

using tl::access_perm;

tl::tape_info tape(std::uint8_t gen, tl::tape_type type = tl::tape_type::data) {
    tl::tape_info t;
    t.type = type;
    if (gen != 0) {
        t.generation = {tl::tape_family::lto, gen};
    }
    return t;
}

tl::drive_info drv(std::uint8_t gen) {
    tl::drive_info d;
    if (gen != 0) {
        d.generation = {tl::tape_family::lto, gen};
    }
    return d;
}

access_perm perm(std::uint8_t tape_gen, std::uint8_t drive_gen) {
    return tl::drive::access_for(tape(tape_gen), drv(drive_gen));
}

} // namespace

TEST_CASE("LTO-1..7 read+write own and prior generation, read two back", "[compat]")
{
    CHECK(perm(7, 7) == access_perm::read_write);
    CHECK(perm(6, 7) == access_perm::read_write);
    CHECK(perm(5, 7) == access_perm::read_only); // N-2 is read-only
    CHECK(perm(4, 7) == access_perm::denied);
}

TEST_CASE("LTO-8 and LTO-9 drop read-back-two", "[compat]")
{
    CHECK(perm(7, 8) == access_perm::read_write);
    CHECK(perm(6, 8) == access_perm::denied); // no LTO-6 in LTO-8
    CHECK(perm(8, 9) == access_perm::read_write);
    CHECK(perm(7, 9) == access_perm::denied); // no LTO-7 in LTO-9
}

TEST_CASE("LTO-10 has no backward compatibility", "[compat]")
{
    CHECK(perm(10, 10) == access_perm::read_write);
    CHECK(perm(9, 10) == access_perm::denied);
}

TEST_CASE("a newer tape in an older drive is incompatible", "[compat]")
{
    CHECK(perm(8, 7) == access_perm::denied);
}

TEST_CASE("undeterminable combinations are unknown, cleaning has no access", "[compat]")
{
    CHECK(perm(0, 8) == access_perm::unknown); // tape generation unknown
    CHECK(perm(8, 0) == access_perm::unknown); // drive generation unknown
    CHECK(tl::drive::access_for(tape(8, tl::tape_type::clean), drv(8)) == access_perm::denied);
}
