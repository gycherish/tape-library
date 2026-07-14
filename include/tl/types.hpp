#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace tl {

/// Sentinel for an element or slot number that is unknown or unassigned.
inline constexpr int invalid_number = -1;

/// LTO generation of a drive or a medium.
enum class lto_gen {
    unknown,
    lto1,
    lto2,
    lto3,
    lto4,
    lto5,
    lto6,
    lto7,
    lto8,
    lto9,
    lto10
};

/// Kind of changer slot.
enum class slot_type {
    unknown,
    data, ///< ordinary storage slot
    mail ///< import/export slot (mailslot)
};

/// Role of a cartridge.
enum class tape_type {
    unknown,
    data, ///< a data cartridge
    clean ///< a cleaning cartridge
};

/// A changer slot and the cartridge it currently holds.
struct slot_info {
    int num{invalid_number}; ///< user-facing slot number within its slot kind
    slot_type type{slot_type::unknown};
    std::string tape_barcode; ///< barcode of the tape in the slot; empty when the slot is empty
};

/// A cartridge in the library, keyed by its barcode. Unlabelled cartridges are
/// not represented (the scan drops them, as they cannot be managed).
struct tape_info {
    std::string barcode; ///< volume tag; the management key
    tape_type type{tape_type::unknown};
    lto_gen supported_lto{lto_gen::unknown};
    bool is_worm{false}; ///< write-once medium
    std::optional<std::uint64_t> capacity; ///< total bytes; nullopt until read from the drive (tape must be loaded)
    std::optional<std::uint64_t> used; ///< bytes used; only the consumer that wrote the tape knows this, the library cannot determine it; nullopt until the consumer records it
};

/// INQUIRY identity of a SCSI device.
struct scsi_id {
    std::string vendor;
    std::string product;
    std::string revision;
    std::string serial; ///< unit serial number
};

/// A tape drive, whether attached to a library or standalone.
struct drive_info {
    std::filesystem::path path; ///< /dev/sg passthrough node the drive is commanded through
    scsi_id id;
    int num{invalid_number}; ///< user-facing data-transfer number in its library; invalid when standalone
    lto_gen supported_lto{lto_gen::unknown};
    std::string tape_barcode; ///< barcode of the loaded tape; empty when no tape is loaded
};

/// A tape library (medium changer) with its drives and inventory.
struct library_info {
    std::filesystem::path path; ///< /dev/sg passthrough node of the changer
    scsi_id id;
    std::vector<drive_info> drives;
    std::vector<tape_info> tapes; ///< cartridges present, from the changer inventory
    std::vector<slot_info> slots; ///< storage and import/export slots
};
using library_infos = std::vector<library_info>;

} // namespace tl
