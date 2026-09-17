#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>

#include "tl/error.hpp"
#include "tl/types.hpp"

namespace tl {

/// Outcome of a read: the bytes delivered plus the informational tape signals
/// that terminate a read. These are normal control flow, never errors.
struct read_result {
    std::size_t bytes{}; ///< bytes read into the buffer (one record)
    bool filemark{}; ///< the read stopped at a filemark (a file boundary); bytes may be 0
    bool end_of_medium{}; ///< the physical end of the medium was reached
};

/// Outcome of a write.
struct write_result {
    std::size_t bytes{}; ///< bytes written
    bool end_of_medium{}; ///< early-warning end-of-medium reached; the caller should wrap up
};

/// A logical position on the medium.
struct position {
    std::uint64_t filemark{}; ///< current file number (filemarks from the start)
    std::uint64_t block{}; ///< current logical block (record) number
};

/// The access a drive has to a medium. `unknown` means it could not be told
/// from the descriptors (load the tape to find out); the others are determined.
/// There is no write-only state: writing a tape format always implies reading.
enum class access_perm {
    unknown,
    denied,
    read_only,
    read_write,
};

/// A tape drive: a blocking, single-user handle to one drive (SSC). Not
/// thread-safe — a single user must serialise access; running devices
/// concurrently is the application's concern (see the examples for wrapping
/// these blocking calls with stdexec). Informational tape conditions (filemark,
/// end-of-medium) are returned as result fields, never as errors.
class drive {
public:
    /// Open the drive at `node` (e.g. /dev/sg4). `num` is the drive's
    /// data-transfer element number within its library (from a scan), or
    /// invalid_number for a standalone drive; it is carried as metadata to
    /// address the drive in changer moves and is not used by the drive's own
    /// commands.
    static result<drive> open(const std::filesystem::path& node, int num);

    /// Read/write access a drive would have to a tape, from their family and
    /// generation (LTO rules); no open needed, so it can be checked before the
    /// slow load. Combinations that cannot be judged yield access_perm::unknown.
    static access_perm access_for(const tape_info& tape, const drive_info& info);

    drive(drive&&) noexcept;
    drive& operator=(drive&&) noexcept;
    drive(const drive&) = delete;
    drive& operator=(const drive&) = delete;
    ~drive();

    /// The drive's data-transfer element number in its library (invalid_number
    /// when standalone), as supplied at open. Metadata for changer moves; the
    /// drive's own operations do not use it.
    int get_number() const;

    /// Read the next record into `buffer`; its size bounds the read. The data
    /// lands directly in the caller's buffer (no copy).
    result<read_result> read(std::span<std::byte> buffer);

    /// Write `data` as one record. The buffer is the caller's and is not copied.
    result<write_result> write(std::span<const std::byte> data);

    /// Write `count` filemarks (file delimiters). `count == 0` flushes buffered
    /// data to the medium without writing a mark; two filemarks are the common
    /// end-of-data convention.
    result<void> write_filemarks(std::uint64_t count);

    /// Write `count` setmarks (a coarser delimiter above filemarks; rarely used).
    result<void> write_setmarks(std::uint64_t count);

    /// Reposition to the beginning of the medium.
    result<void> rewind();

    /// Move `count` records forward (positive) or backward (negative) from the
    /// current position.
    result<void> space_blocks(std::int64_t count);

    /// Skip `count` filemarks forward (positive) or backward (negative) — i.e.
    /// move over whole files relative to the current position.
    result<void> space_filemarks(std::int64_t count);

    /// Skip `count` setmarks forward (positive) or backward (negative).
    result<void> space_setmarks(std::int64_t count);

    /// Move forward to end-of-data, the append point past the last written record.
    result<void> space_to_eod();

    /// Seek directly to logical block `block` (absolute, fast). Sent as LOCATE(10)
    /// whenever the block fits in 32 bits, which older drives also take.
    result<void> locate_to_block(std::uint64_t block);

    /// Seek directly to file `filemark` (absolute), by file-level LOCATE. Drives
    /// that do not support locating by logical file reject it with
    /// illegal_request; locate_to_block is the widely supported alternative.
    result<void> locate_to_filemark(std::uint64_t filemark);

    /// Thread the inserted cartridge and make it ready. The cartridge is placed
    /// by the changer (or by hand); this only readies it.
    result<void> load();

    /// Rewind and eject the cartridge so it can be removed or picked.
    result<void> unload();

    /// Lock the cartridge in the drive so it cannot be ejected during critical
    /// operations (PREVENT MEDIUM REMOVAL).
    result<void> lock();

    /// Release the lock (ALLOW MEDIUM REMOVAL).
    result<void> unlock();

    /// Current fixed record size in bytes, or 0 for variable-length mode.
    result<std::size_t> get_block_size() const;

    /// Set the record size: 0 selects variable-length records, or a fixed byte size.
    result<void> set_block_size(std::size_t size);

    /// Report the current position (file and block).
    result<position> get_position() const;

    /// The tape family and generation of the loaded medium.
    result<tape_generation> get_tape_generation() const;

    /// Read/write access to the currently loaded medium, decided from the
    /// drive's REPORT DENSITY SUPPORT (authoritative and format-agnostic).
    /// Errors with no_medium when no tape is loaded. Yields access_perm::unknown
    /// when the drive does not name the medium's density, which is a drive that
    /// has said nothing rather than one that has refused.
    result<access_perm> get_access_perm() const;

    /// The loaded medium's total and remaining capacity, from the drive's Tape
    /// Capacity log page (a status read, no motion). Errors with no_medium when
    /// no tape is loaded. Values are approximate (see tape_capacity).
    result<tape_capacity> get_capacity() const;

    /// The loaded cartridge's identity from its medium auxiliary memory (serial,
    /// manufacturer, load count), read without spooling the tape. Errors with
    /// no_medium when no cartridge is loaded.
    result<mam_info> get_mam() const;

    /// Whether a cartridge is loaded and ready.
    result<bool> is_tape_loaded() const;

    /// Whether the loaded medium is write-protected (its physical tab).
    result<bool> is_write_protected() const;

    /// Whether hardware data compression is enabled.
    result<bool> is_compression_enabled() const;

    /// Enable hardware data compression for subsequent writes.
    result<void> enable_compression();

    /// Disable hardware data compression for subsequent writes.
    result<void> disable_compression();

private:
    drive() noexcept;
    struct impl;
    std::unique_ptr<impl> impl_;
};

} // namespace tl
