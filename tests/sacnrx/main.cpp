#include "lumen/sacnrx/sacnrx.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

namespace {

int checks = 0;
int failures = 0;

void check(bool passed, const char* expression, int line) {
    ++checks;
    if (!passed) {
        ++failures;
        std::cerr << "CHECK failed at line " << line << ": "
                  << expression << '\n';
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

void put_be16(
    std::vector<std::uint8_t>& bytes,
    std::size_t offset,
    std::uint16_t value) {
    bytes[offset] = static_cast<std::uint8_t>(value >> 8U);
    bytes[offset + 1] = static_cast<std::uint8_t>(value & 0xFFU);
}

void put_be32(
    std::vector<std::uint8_t>& bytes,
    std::size_t offset,
    std::uint32_t value) {
    bytes[offset] = static_cast<std::uint8_t>(value >> 24U);
    bytes[offset + 1] = static_cast<std::uint8_t>((value >> 16U) & 0xFFU);
    bytes[offset + 2] = static_cast<std::uint8_t>((value >> 8U) & 0xFFU);
    bytes[offset + 3] = static_cast<std::uint8_t>(value & 0xFFU);
}

void put_pdu_length(
    std::vector<std::uint8_t>& bytes,
    std::size_t offset,
    std::size_t length) {
    const auto value = static_cast<std::uint16_t>(
        0x7000U | static_cast<unsigned int>(length));
    put_be16(bytes, offset, value);
}

lumen::sacnrx::DataPacket make_packet(
    const lumen::sacnrx::Cid& cid,
    std::uint16_t universe,
    std::uint8_t priority,
    std::uint8_t sequence,
    std::vector<std::uint8_t> slots) {
    lumen::sacnrx::DataPacket packet;
    packet.cid = cid;
    packet.universe = universe;
    packet.priority = priority;
    packet.sequence = sequence;
    packet.slots = std::move(slots);
    return packet;
}

std::vector<std::uint8_t> make_wire_packet(
    const lumen::sacnrx::DataPacket& packet) {
    constexpr std::array<std::uint8_t, 12> identifier{
        'A', 'S', 'C', '-', 'E', '1', '.', '1', '7', 0, 0, 0};

    const std::size_t property_count = packet.slots.size() + 1U;
    const std::size_t packet_size = 125U + property_count;
    std::vector<std::uint8_t> bytes(packet_size, 0);

    bytes[1] = 0x10;
    for (std::size_t i = 0; i < identifier.size(); ++i) {
        bytes[4 + i] = identifier[i];
    }

    put_pdu_length(bytes, 16, packet_size - 16U);
    put_be32(bytes, 18, 0x00000004U);
    for (std::size_t i = 0; i < packet.cid.size(); ++i) {
        bytes[22 + i] = packet.cid[i];
    }

    put_pdu_length(bytes, 38, packet_size - 38U);
    put_be32(bytes, 40, 0x00000002U);
    bytes[108] = packet.priority;
    bytes[111] = packet.sequence;
    put_be16(bytes, 113, packet.universe);

    put_pdu_length(bytes, 115, packet_size - 115U);
    bytes[117] = 0x02;
    bytes[118] = 0xA1;
    put_be16(bytes, 121, 1);
    put_be16(bytes, 123, static_cast<std::uint16_t>(property_count));
    bytes[125] = 0;
    for (std::size_t i = 0; i < packet.slots.size(); ++i) {
        bytes[126 + i] = packet.slots[i];
    }

    return bytes;
}

}  // namespace

int main() {
    using namespace lumen::sacnrx;

    Cid cid_a{};
    cid_a[15] = 1;
    Cid cid_b{};
    cid_b[15] = 2;
    Cid cid_c{};
    cid_c[15] = 3;

    const DataPacket wire_source =
        make_packet(cid_a, 1, 100, 10, {1, 127, 255});
    const auto wire = make_wire_packet(wire_source);
    const ParseResult parsed = parse_data_packet(wire);

    CHECK(parsed.ok());
    CHECK(parsed.packet.universe == 1);
    CHECK(parsed.packet.priority == 100);
    CHECK(parsed.packet.sequence == 10);
    CHECK(parsed.packet.cid == cid_a);
    CHECK(parsed.packet.slots == wire_source.slots);

    auto bad_root_vector = wire;
    put_be32(bad_root_vector, 18, 5);
    CHECK(parse_data_packet(bad_root_vector).error ==
          ParseError::invalid_root_vector);

    auto bad_start_code = wire;
    bad_start_code[125] = 1;
    CHECK(parse_data_packet(bad_start_code).error ==
          ParseError::invalid_start_code);

    Receiver receiver;
    CHECK(receiver.ingest(
              make_packet(cid_a, 1, 100, 10, {5, 200}), 100).status ==
          IngestStatus::accepted);
    CHECK(receiver.ingest(
              make_packet(cid_b, 1, 100, 200, {9, 10, 30}), 100).status ==
          IngestStatus::accepted);
    CHECK(receiver.ingest(
              make_packet(cid_c, 1, 90, 1, {250, 250, 250}), 100).status ==
          IngestStatus::accepted);

    const MergedData first_merge = receiver.merged(1);
    const std::vector<std::uint8_t> expected_first{9, 200, 30};
    CHECK(first_merge.priority == std::optional<std::uint8_t>{100});
    CHECK(first_merge.slots == expected_first);

    CHECK(receiver.ingest(
              make_packet(cid_a, 1, 90, 11, {5, 200}), 110).status ==
          IngestStatus::accepted);
    const std::vector<std::uint8_t> expected_second{9, 10, 30};
    CHECK(receiver.merged(1).slots == expected_second);

    CHECK(receiver.ingest(
              make_packet(cid_b, 1, 90, 201, {9, 10, 30}), 120).status ==
          IngestStatus::accepted);
    const std::vector<std::uint8_t> expected_third{250, 250, 250};
    CHECK(receiver.merged(1).slots == expected_third);
    CHECK(receiver.source_count(1) == 3);

    Receiver sequence_receiver;
    CHECK(sequence_receiver.ingest(
              make_packet(cid_a, 2, 100, 254, {1}), 10).status ==
          IngestStatus::accepted);
    const IngestResult wrapped = sequence_receiver.ingest(
        make_packet(cid_a, 2, 100, 1, {2}), 20);
    CHECK(wrapped.status == IngestStatus::accepted);
    CHECK(wrapped.missing_sequences == 2);
    CHECK(sequence_receiver.source(2, cid_a)->missing_sequences == 2);
    CHECK(sequence_receiver.ingest(
              make_packet(cid_a, 2, 100, 1, {3}), 30).status ==
          IngestStatus::duplicate);
    CHECK(sequence_receiver.ingest(
              make_packet(cid_a, 2, 100, 0, {4}), 30).status ==
          IngestStatus::out_of_order);
    CHECK(sequence_receiver.source(2, cid_a)->sequence == 1);

    Receiver timeout_receiver;
    CHECK(timeout_receiver.ingest(
              make_packet(cid_b, 7, 50, 10, {1}), 100).status ==
          IngestStatus::accepted);
    CHECK(timeout_receiver.expire(199, 100) == 0);
    CHECK(timeout_receiver.expire(200, 100) == 1);
    CHECK(timeout_receiver.source_count() == 0);

    const std::vector<std::uint8_t> encoded = receiver.encode_state();
    Receiver restored;
    std::string error;
    CHECK(restored.decode_state(encoded, &error));
    CHECK(restored.encode_state() == encoded);
    CHECK(restored.merged(1).slots == expected_third);

    auto invalid_state = encoded;
    invalid_state.push_back(0);
    const auto prior_state = restored.encode_state();
    CHECK(!restored.decode_state(invalid_state, &error));
    CHECK(restored.encode_state() == prior_state);

    if (failures == 0) {
        std::cout << "CHECK PASS " << checks << '/' << checks << '\n';
        return 0;
    }

    std::cout << "CHECK FAIL " << (checks - failures) << '/' << checks
              << '\n';
    return 1;
}
