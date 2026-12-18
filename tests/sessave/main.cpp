#include "lumen/sessave/sessave.hpp"

#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <span>
#include <string>

using lumen::sessave::AutosaveRing;
using lumen::sessave::Buffer;
using lumen::sessave::Error;
using lumen::sessave::ExecutorLevel;
using lumen::sessave::ProgrammerValue;
using lumen::sessave::Snapshot;

namespace {

int checks = 0;
int failures = 0;

#define CHECK(expression)                                                    \
    do {                                                                     \
        ++checks;                                                            \
        if (!(expression)) {                                                 \
            ++failures;                                                      \
            std::cerr << "CHECK FAIL: " #expression << '\n';                 \
        }                                                                    \
    } while (false)

void put_u16(Buffer& bytes, std::uint16_t value) {
    for (unsigned int index = 0; index < 2U; ++index) {
        const auto shift = 8U * index;
        bytes.push_back(static_cast<std::byte>((value >> shift) & 0xffU));
    }
}

void put_u32(Buffer& bytes, std::uint32_t value) {
    for (unsigned int index = 0; index < 4U; ++index) {
        const auto shift = 8U * index;
        bytes.push_back(static_cast<std::byte>((value >> shift) & 0xffU));
    }
}

void put_u64(Buffer& bytes, std::uint64_t value) {
    for (unsigned int index = 0; index < 8U; ++index) {
        const auto shift = 8U * index;
        bytes.push_back(static_cast<std::byte>((value >> shift) & 0xffU));
    }
}

void put_text(Buffer& bytes, const std::string& value) {
    put_u32(bytes, static_cast<std::uint32_t>(value.size()));
    for (const char character : value) {
        bytes.push_back(
            static_cast<std::byte>(static_cast<unsigned char>(character)));
    }
}

std::uint32_t test_checksum(std::span<const std::byte> bytes) {
    std::uint32_t checksum = 2166136261U;
    for (const std::byte value : bytes) {
        checksum ^= static_cast<std::uint32_t>(
            std::to_integer<std::uint8_t>(value));
        checksum *= 16777619U;
    }
    return checksum;
}

Buffer make_v1_buffer(const Snapshot& snapshot) {
    Buffer payload;
    put_text(payload, snapshot.workspace);
    put_text(payload, snapshot.page);

    put_u32(payload, static_cast<std::uint32_t>(snapshot.selection.size()));
    for (const std::uint32_t id : snapshot.selection) {
        put_u32(payload, id);
    }

    put_u32(payload, static_cast<std::uint32_t>(snapshot.executor_levels.size()));
    for (const ExecutorLevel& item : snapshot.executor_levels) {
        put_text(payload, item.executor_id);
        put_u64(payload, std::bit_cast<std::uint64_t>(item.level));
    }

    Buffer encoded;
    encoded.push_back(static_cast<std::byte>('L'));
    encoded.push_back(static_cast<std::byte>('S'));
    encoded.push_back(static_cast<std::byte>('E'));
    encoded.push_back(static_cast<std::byte>('S'));
    put_u16(encoded, 1U);
    put_u32(encoded, static_cast<std::uint32_t>(payload.size()));
    encoded.insert(encoded.end(), payload.begin(), payload.end());
    put_u32(encoded, test_checksum(encoded));
    return encoded;
}

Snapshot sample_snapshot() {
    Snapshot snapshot;
    snapshot.workspace = "studio";
    snapshot.page = "front";
    snapshot.selection = {2U, 9U};
    snapshot.executor_levels = {
        {"Executor A", 0.25},
        {"Executor B", 0.75}
    };
    snapshot.programmer_values = {
        {"colour", 0.5},
        {"intensity", 0.8}
    };
    return snapshot;
}

} // namespace

int main() {
    using namespace lumen::sessave;

    const Snapshot snapshot = sample_snapshot();
    CHECK(validate(snapshot) == Error::None);

    const Result<Buffer> encoded = encode(snapshot);
    CHECK(static_cast<bool>(encoded));

    Snapshot reordered = snapshot;
    std::reverse(reordered.selection.begin(), reordered.selection.end());
    std::reverse(reordered.executor_levels.begin(), reordered.executor_levels.end());
    std::reverse(
        reordered.programmer_values.begin(),
        reordered.programmer_values.end());
    const Result<Buffer> reordered_encoded = encode(reordered);
    CHECK(static_cast<bool>(reordered_encoded));
    CHECK(reordered_encoded.value == encoded.value);

    const Result<Snapshot> decoded = decode(encoded.value);
    CHECK(static_cast<bool>(decoded));
    CHECK(decoded.value == snapshot);

    const Result<Buffer> reencoded = encode(decoded.value);
    CHECK(static_cast<bool>(reencoded));
    CHECK(reencoded.value == encoded.value);

    Buffer corrupted = encoded.value;
    corrupted[10] ^= std::byte{0x01};
    const Result<Snapshot> corrupt_result = decode(corrupted);
    CHECK(!corrupt_result);
    CHECK(corrupt_result.error == Error::ChecksumMismatch);

    Buffer truncated = encoded.value;
    truncated.pop_back();
    const Result<Snapshot> truncated_result = decode(truncated);
    CHECK(!truncated_result);
    CHECK(truncated_result.error == Error::Malformed);

    Snapshot invalid = snapshot;
    invalid.executor_levels[0].level = 1.5;
    CHECK(validate(invalid) == Error::InvalidSnapshot);
    const Result<Buffer> invalid_encoded = encode(invalid);
    CHECK(!invalid_encoded);
    CHECK(invalid_encoded.error == Error::InvalidSnapshot);

    Snapshot legacy;
    legacy.workspace = "legacy-show";
    legacy.page = "main";
    legacy.selection = {9U, 2U};
    legacy.executor_levels = {{"Executor", 0.4}};
    const Buffer legacy_bytes = make_v1_buffer(legacy);

    const Result<Snapshot> migrated = decode(legacy_bytes);
    CHECK(static_cast<bool>(migrated));
    CHECK(migrated.value.workspace == "legacy-show");
    CHECK(migrated.value.page == "main");
    CHECK(migrated.value.selection == std::vector<std::uint32_t>({2U, 9U}));
    CHECK(migrated.value.programmer_values.empty());
    CHECK(static_cast<bool>(restore(legacy_bytes)));

    Snapshot invalid_legacy = legacy;
    invalid_legacy.executor_levels[0].level = 2.0;
    const Result<Snapshot> rejected_legacy =
        decode(make_v1_buffer(invalid_legacy));
    CHECK(!rejected_legacy);
    CHECK(rejected_legacy.error == Error::InvalidSnapshot);

    AutosaveRing ring(2U);
    CHECK(ring.status() == Error::None);
    const Result<Snapshot> empty_restore = ring.restore_latest();
    CHECK(!empty_restore);
    CHECK(empty_restore.error == Error::NoAutosave);

    Snapshot second = snapshot;
    second.page = "second";
    Snapshot third = snapshot;
    third.page = "third";

    const auto first_save = ring.save(snapshot);
    const auto second_save = ring.save(second);
    const auto third_save = ring.save(third);
    CHECK(static_cast<bool>(first_save) && first_save.value == 0U);
    CHECK(static_cast<bool>(second_save) && second_save.value == 1U);
    CHECK(static_cast<bool>(third_save) && third_save.value == 0U);
    CHECK(ring.write_count() == 3U);

    const auto generation_zero = ring.slot_generation(0U);
    const auto generation_one = ring.slot_generation(1U);
    CHECK(generation_zero.has_value() && generation_zero.value() == 3U);
    CHECK(generation_one.has_value() && generation_one.value() == 2U);

    const Result<Snapshot> latest = ring.restore_latest();
    CHECK(static_cast<bool>(latest));
    CHECK(latest.value.page == "third");

    AutosaveRing invalid_ring(0U);
    CHECK(invalid_ring.status() == Error::InvalidSlotCount);
    CHECK(invalid_ring.save(snapshot).error == Error::InvalidSlotCount);

    if (failures == 0) {
        std::cout << "CHECK PASS " << checks << "/" << checks << '\n';
        return 0;
    }

    std::cout << "CHECK FAIL " << (checks - failures) << "/" << checks << '\n';
    return 1;
}
