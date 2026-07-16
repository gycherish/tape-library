#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace tl {

/// Sentinel for an element or slot number that is unknown or unassigned.
inline constexpr int invalid_number = -1;

/// Tape technology family of a drive or a medium.
enum class tape_family : std::uint8_t {
    unknown,
    lto
};

/// A specific tape generation: its family plus a family-local ordinal (LTO
/// 1..10). A number of 0 means the family is known but the generation is not.
struct tape_generation {
    tape_family family{tape_family::unknown};
    std::uint8_t number{};

    bool operator==(const tape_generation&) const = default;
};

/// Human-readable name of a generation, e.g. "LTO-8", "LTO" or "unknown".
inline std::string tape_generation_name(const tape_generation& gen) {
    switch (gen.family) {
    case tape_family::lto:
        return gen.number == 0 ? "LTO" : "LTO-" + std::to_string(gen.number);
    case tape_family::unknown:
        break;
    }
    return "unknown";
}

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

/// A tape's maximum and remaining capacity in bytes, as reported by the drive.
/// These are approximate: coarse (megabyte) units, affected by hardware
/// compression, and consumed by data records, filemarks and format overhead.
/// The amount physically written is roughly total - remaining.
struct tape_capacity {
    std::uint64_t total{};
    std::uint64_t remaining{};
};

/// A cartridge in the library, keyed by its barcode. Unlabelled cartridges are
/// not represented (the scan drops them, as they cannot be managed).
struct tape_info {
    std::string barcode; ///< volume tag; the management key
    tape_type type{tape_type::unknown};
    tape_generation generation; ///< tape family and generation
    bool is_worm{false}; ///< write-once medium
    std::optional<tape_capacity> capacity; ///< drive-reported total/remaining; nullopt until read from the drive (tape must be loaded)
    std::optional<std::uint64_t> used; ///< user data bytes written, as recorded by the consumer; the library cannot derive it
};

/// A cartridge's identity from its medium auxiliary memory (MAM / cartridge
/// memory), read by the drive without spooling the tape. Fields are empty or
/// zero when the cartridge does not carry that attribute.
struct mam_info {
    std::string serial; ///< medium serial number
    std::string manufacturer; ///< medium manufacturer
    std::string manufacture_date; ///< medium manufacture date (YYYYMMDD)
    std::uint64_t load_count{}; ///< times the cartridge has been loaded into a drive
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
    tape_generation generation; ///< tape family and generation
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
