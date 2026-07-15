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
    lto,
    t10000
    // extend with ibm_3592, etc. as support is added
};

/// A specific tape generation: its family plus a family-local ordinal (LTO
/// 1..10; T10000 A..D as 1..4). A number of 0 means the family is known but the
/// generation is not (e.g. inferred from a barcode that carries no generation).
struct tape_generation {
    tape_family family{tape_family::unknown};
    std::uint8_t number{};

    bool operator==(const tape_generation&) const = default;
};

/// Human-readable name of a generation, e.g. "LTO-8", "T10000B", "T10000"
/// (family known but generation not) or "unknown".
inline std::string tape_generation_name(const tape_generation& gen) {
    switch (gen.family) {
    case tape_family::lto:
        return gen.number == 0 ? "LTO" : "LTO-" + std::to_string(gen.number);
    case tape_family::t10000:
        return gen.number == 0
            ? "T10000"
            : "T10000" + std::string(1, static_cast<char>('A' + gen.number - 1));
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

/// A cartridge in the library, keyed by its barcode. Unlabelled cartridges are
/// not represented (the scan drops them, as they cannot be managed).
struct tape_info {
    std::string barcode; ///< volume tag; the management key
    tape_type type{tape_type::unknown};
    tape_generation generation; ///< tape family and generation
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
