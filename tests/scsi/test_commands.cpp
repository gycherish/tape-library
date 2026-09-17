#include <cstddef>
#include <catch2/catch_test_macros.hpp>
#include "tl/scsi/commands.hpp"

using tl::scsi::locate_target;
using tl::scsi::space_code;

TEST_CASE("simple fixed-opcode CDBs", "[scsi][commands]")
{
    CHECK(tl::scsi::build_test_unit_ready()[0] == std::byte{0x00});
    CHECK(tl::scsi::build_rewind()[0] == std::byte{0x01});
    CHECK(tl::scsi::build_initialize_element_status()[0] == std::byte{0x07});
}

TEST_CASE("SPACE encodes code and a signed 24-bit count", "[scsi][commands]")
{
    const auto forward = tl::scsi::build_space(space_code::filemarks, 5);
    CHECK(forward[0] == std::byte{0x11});
    CHECK(forward[1] == std::byte{0x01}); // filemarks
    CHECK(forward[2] == std::byte{0x00});
    CHECK(forward[3] == std::byte{0x00});
    CHECK(forward[4] == std::byte{0x05});

    const auto backward = tl::scsi::build_space(space_code::filemarks, -1);
    CHECK(backward[2] == std::byte{0xFF}); // -1 as 24-bit two's complement
    CHECK(backward[3] == std::byte{0xFF});
    CHECK(backward[4] == std::byte{0xFF});

    CHECK(tl::scsi::build_space(space_code::end_of_data, 0)[1] == std::byte{0x03});
}

TEST_CASE("LOCATE(10) encodes a 32-bit block and partition", "[scsi][commands]")
{
    const auto to_block = tl::scsi::build_locate10(0x01020304);
    CHECK(to_block.size() == 10);
    CHECK(to_block[0] == std::byte{0x2B});
    CHECK(to_block[1] == std::byte{0x00}); // no change partition
    CHECK(to_block[3] == std::byte{0x01}); // block address, big-endian
    CHECK(to_block[4] == std::byte{0x02});
    CHECK(to_block[5] == std::byte{0x03});
    CHECK(to_block[6] == std::byte{0x04});
    CHECK(to_block[8] == std::byte{0x00});

    const auto in_partition = tl::scsi::build_locate10(7, 1);
    CHECK(in_partition[1] == std::byte{0x02}); // CP
    CHECK(in_partition[6] == std::byte{0x07});
    CHECK(in_partition[8] == std::byte{0x01}); // partition 1
}

TEST_CASE("LOCATE(16) encodes target, partition and identifier", "[scsi][commands]")
{
    const auto to_block = tl::scsi::build_locate(locate_target::block, 100);
    CHECK(to_block[0] == std::byte{0x92});
    CHECK(to_block[1] == std::byte{0x00}); // DEST_TYPE block, no change partition
    CHECK(to_block[11] == std::byte{0x64}); // identifier low byte (100)

    const auto to_file = tl::scsi::build_locate(locate_target::file, 3, 1);
    CHECK(to_file[1] == std::byte{0x0A}); // DEST_TYPE file (1<<3) | CP (0x02)
    CHECK(to_file[3] == std::byte{0x01}); // partition 1
    CHECK(to_file[11] == std::byte{0x03});
}

TEST_CASE("WRITE FILEMARKS encodes count and setmark bit", "[scsi][commands]")
{
    const auto two = tl::scsi::build_write_filemarks(2);
    CHECK(two[0] == std::byte{0x10});
    CHECK(two[1] == std::byte{0x00});
    CHECK(two[4] == std::byte{0x02});

    CHECK(tl::scsi::build_write_filemarks(1, true)[1] == std::byte{0x02}); // WSMK
}

TEST_CASE("READ and WRITE encode length and the fixed bit", "[scsi][commands]")
{
    const auto variable_read = tl::scsi::build_read(65536, false);
    CHECK(variable_read[0] == std::byte{0x08});
    CHECK(variable_read[1] == std::byte{0x00}); // variable
    CHECK(variable_read[2] == std::byte{0x01}); // 65536 = 0x010000
    CHECK(variable_read[3] == std::byte{0x00});
    CHECK(variable_read[4] == std::byte{0x00});

    const auto fixed_write = tl::scsi::build_write(4, true);
    CHECK(fixed_write[0] == std::byte{0x0A});
    CHECK(fixed_write[1] == std::byte{0x01}); // fixed
    CHECK(fixed_write[4] == std::byte{0x04});
}

TEST_CASE("LOAD UNLOAD and PREVENT ALLOW encode their action bit", "[scsi][commands]")
{
    CHECK(tl::scsi::build_load_unload(true)[4] == std::byte{0x01}); // load
    CHECK(tl::scsi::build_load_unload(false)[4] == std::byte{0x00}); // unload
    CHECK(tl::scsi::build_prevent_allow(true)[4] == std::byte{0x01}); // prevent
    CHECK(tl::scsi::build_prevent_allow(false)[4] == std::byte{0x00}); // allow
}

TEST_CASE("MOVE MEDIUM encodes transport, source and destination",
    "[scsi][commands]")
{
    const auto cdb = tl::scsi::build_move_medium(1, 1000, 500);
    CHECK(cdb[0] == std::byte{0xA5});
    CHECK(cdb[3] == std::byte{0x01}); // transport 1
    CHECK(cdb[4] == std::byte{0x03}); // source 1000 = 0x03E8
    CHECK(cdb[5] == std::byte{0xE8});
    CHECK(cdb[6] == std::byte{0x01}); // destination 500 = 0x01F4
    CHECK(cdb[7] == std::byte{0xF4});
}
