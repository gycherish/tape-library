#pragma once

#include <charconv>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

namespace tl {

/// Sentinel for an element or slot number that is unknown or unassigned.
inline constexpr int invalid_number = -1;

/// Tape technology family of a drive or a medium.
enum class tape_family {
    unknown,
    lto
};

constexpr std::string_view to_string(tape_family family) noexcept {
    switch (family) {
    case tape_family::lto: return "lto";
    case tape_family::unknown:
    default: return "unknown";
    }
}

constexpr tape_family from_tape_family_string(std::string_view str) noexcept {
    if (str == "lto") return tape_family::lto;
    return tape_family::unknown;
}

struct tape_generation;
inline std::string tape_generation_name(const tape_generation& gen) noexcept;
inline tape_generation from_tape_generation_name(std::string_view name) noexcept;
/// A specific tape generation: its family plus a family-local ordinal (LTO
/// 1..10). A number of 0 means the family is known but the generation is not.
struct tape_generation {
    tape_family family{tape_family::unknown};
    std::uint8_t number{};

    bool operator==(const tape_generation&) const = default;

    friend void to_json(nlohmann::json& json, const tape_generation& gen) {
        json = nlohmann::json{
            {"family", to_string(gen.family)},
            {"gen", tape_generation_name(gen)}
        };
    }

    friend void from_json(const nlohmann::json& json, tape_generation& gen) {
        gen = from_tape_generation_name(json.at("gen").get<std::string>());
    }
};

/// Human-readable name of a generation, e.g. "LTO-8", "LTO" or "unknown".
inline std::string tape_generation_name(const tape_generation& gen) noexcept {
    switch (gen.family) {
    case tape_family::lto: return gen.number == 0 ? "LTO" : "LTO-" + std::to_string(gen.number);
    case tape_family::unknown: return "unknown";
    }
    return "unknown";
}

/// Parse a canonical generation name produced by tape_generation_name.
inline tape_generation from_tape_generation_name(std::string_view name) noexcept {
    if (name == "LTO") {
        return {.family = tape_family::lto, .number = 0};
    }

    constexpr std::string_view prefix{"LTO-"};
    if (!name.starts_with(prefix) || name.size() == prefix.size() || name[prefix.size()] == '0') {
        return {.family = tape_family::unknown, .number = 0};
    }

    unsigned int number{};
    const char* const number_begin = name.data() + prefix.size();
    const char* const name_end = name.data() + name.size();
    const auto [parse_end, error] = std::from_chars(number_begin, name_end, number);
    if (error != std::errc{} || parse_end != name_end || number > 10) {
        return {.family = tape_family::unknown, .number = 0};
    }
    return {.family = tape_family::lto, .number = static_cast<std::uint8_t>(number)};
}

/// Kind of changer slot.
enum class slot_type {
    unknown,
    data, ///< ordinary storage slot
    mail ///< import/export slot (mailslot)
};

constexpr std::string_view to_string(slot_type type) noexcept {
    switch (type) {
    case slot_type::data: return "data";
    case slot_type::mail: return "mail";
    case slot_type::unknown:
    default: return "unknown";
    }
}

constexpr slot_type from_slot_type_string(std::string_view str) noexcept {
    if (str == "data") return slot_type::data;
    if (str == "mail") return slot_type::mail;
    return slot_type::unknown;
}

/// Role of a cartridge.
enum class tape_type {
    unknown,
    data, ///< a data cartridge
    clean ///< a cleaning cartridge
};

constexpr std::string_view to_string(tape_type type) noexcept {
    switch (type) {
    case tape_type::data: return "data";
    case tape_type::clean: return "clean";
    case tape_type::unknown:
    default: return "unknown";
    }
}

constexpr tape_type from_tape_type_string(std::string_view str) noexcept {
    if (str == "data") return tape_type::data;
    if (str == "clean") return tape_type::clean;
    return tape_type::unknown;
}

/// A changer slot and the cartridge it currently holds.
struct slot_info {
    int num{invalid_number}; ///< user-facing slot number within its slot kind
    slot_type type{slot_type::unknown};
    std::string tape_barcode; ///< barcode of the tape in the slot; empty when the slot is empty

    friend void to_json(nlohmann::json& json, const slot_info& slot) {
        json = nlohmann::json{
            {"type", to_string(slot.type)},
            {"num", slot.num},
            {"tape", slot.tape_barcode}
        };
    }

    friend void from_json(const nlohmann::json& json, slot_info& slot) {
        slot.num = json.at("num");
        slot.type = from_slot_type_string(json.at("type").get<std::string>());
        slot.tape_barcode = json.at("tape");
    }
};

/// A tape's maximum and remaining capacity in bytes, as reported by the drive.
/// These are approximate: coarse (megabyte) units, affected by hardware
/// compression, and consumed by data records, filemarks and format overhead.
/// The amount physically written is roughly total - remaining.
struct tape_capacity {
    std::uint64_t total{};
    std::uint64_t remaining{};

    friend void to_json(nlohmann::json& json, const tape_capacity& cap) {
        json = nlohmann::json{
            {"totalBytes", cap.total},
            {"remainingBytes", cap.remaining}
        };
    }

    friend void from_json(const nlohmann::json& json, tape_capacity& cap) {
        cap.total = json.at("totalBytes");
        cap.remaining = json.at("remainingBytes");
    }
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

    friend void to_json(nlohmann::json& json, const tape_info& tape) {
        json = nlohmann::json{
            {"barcode", tape.barcode},
            {"type", to_string(tape.type)},
            {"gen", tape.generation},
            {"worm", tape.is_worm},
            {"capacity", tape.capacity},
            {"usedBytes", tape.used}
        };
    }

    friend void from_json(const nlohmann::json& json, tape_info& tape) {
        tape.barcode = json.at("barcode");
        tape.type = from_tape_type_string(json.at("type").get<std::string>());
        tape.generation = json.at("gen");
        tape.is_worm = json.at("worm");
        if (const auto& capacity = json.at("capacity"); capacity.is_null()) {
            tape.capacity.reset();
        }
        else {
            tape.capacity = capacity.get<tape_capacity>();
        }
        if (const auto& used = json.at("usedBytes"); used.is_null()) {
            tape.used.reset();
        }
        else {
            tape.used = used.get<std::uint64_t>();
        }
    }
};

/// A cartridge's identity from its medium auxiliary memory (MAM / cartridge
/// memory), read by the drive without spooling the tape. Fields are empty or
/// zero when the cartridge does not carry that attribute.
struct mam_info {
    std::string serial; ///< medium serial number
    std::string manufacturer; ///< medium manufacturer
    std::string manufacture_date; ///< medium manufacture date (YYYYMMDD)
    std::uint64_t load_count{}; ///< times the cartridge has been loaded into a drive

    friend void to_json(nlohmann::json& json, const mam_info& info) {
        json = nlohmann::json{
            {"serial", info.serial},
            {"manufacturer", info.manufacturer},
            {"manufactureDate", info.manufacture_date},
            {"loadCount", info.load_count}
        };
    }

    friend void from_json(const nlohmann::json& json, mam_info& info) {
        info.serial = json.at("serial");
        info.manufacturer = json.at("manufacturer");
        info.manufacture_date = json.at("manufactureDate");
        info.load_count = json.at("loadCount");
    }
};

/// INQUIRY identity of a SCSI device.
struct scsi_id {
    std::string vendor;
    std::string product;
    std::string revision;
    std::string serial; ///< unit serial number

    friend void to_json(nlohmann::json& json, const scsi_id& id) {
        json = nlohmann::json{
            {"vendor", id.vendor},
            {"product", id.product},
            {"revision", id.revision},
            {"serial", id.serial}
        };
    }

    friend void from_json(const nlohmann::json& json, scsi_id& id) {
        id.vendor = json.at("vendor");
        id.product = json.at("product");
        id.revision = json.at("revision");
        id.serial = json.at("serial");
    }
};

/// A tape drive, whether attached to a library or standalone.
struct drive_info {
    std::filesystem::path path; ///< /dev/sg passthrough node the drive is commanded through
    scsi_id id;
    int num{invalid_number}; ///< user-facing data-transfer number in its library; invalid when standalone
    tape_generation generation; ///< tape family and generation
    std::string tape_barcode; ///< barcode of the loaded tape; empty when no tape is loaded

    friend void to_json(nlohmann::json& json, const drive_info& drive) {
        json = nlohmann::json{
            {"path", drive.path.string()},
            {"id", drive.id},
            {"num", drive.num},
            {"gen", drive.generation},
            {"tape", drive.tape_barcode}
        };
    }

    friend void from_json(const nlohmann::json& json, drive_info& drive) {
        drive.path = json.at("path").get<std::string>();
        json.at("id").get_to(drive.id);
        drive.num = json.at("num");
        json.at("gen").get_to(drive.generation);
        drive.tape_barcode = json.at("tape");
    }
};

/// A tape library (medium changer) with its drives and inventory.
struct library_info {
    std::filesystem::path path; ///< /dev/sg passthrough node of the changer
    scsi_id id;
    std::vector<drive_info> drives;
    std::vector<tape_info> tapes; ///< cartridges present, from the changer inventory
    std::vector<slot_info> slots; ///< storage and import/export slots

    friend void to_json(nlohmann::json& json, const library_info& library) {
        json = nlohmann::json{
            {"path", library.path.string()},
            {"id", library.id},
            {"drives", library.drives},
            {"tapes", library.tapes},
            {"slots", library.slots}
        };
    }

    friend void from_json(const nlohmann::json& json, library_info& library) {
        library.path = json.at("path").get<std::string>();
        json.at("id").get_to(library.id);
        json.at("drives").get_to(library.drives);
        json.at("tapes").get_to(library.tapes);
        json.at("slots").get_to(library.slots);
    }
};
using library_infos = std::vector<library_info>;

} // namespace tl
