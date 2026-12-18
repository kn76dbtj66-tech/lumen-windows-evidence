#include "lumen/tcrobust/tcrobust.hpp"

#include <array>
#include <cstdint>
#include <iostream>

using namespace lumen::tcrobust;

namespace {

int checks = 0;
int failures = 0;

#define CHECK(expression) do { \
    ++checks; \
    if (!(expression)) { \
        ++failures; \
        std::cerr << "FAIL line " << __LINE__ << ": " #expression "\n"; \
    } \
} while (false)

DecodeResult sample(Profile profile, Label label, std::uint32_t sequence) {
    return {Error::none, profile, label, sequence};
}

} // namespace

int main() {
    const Profile p25{Rate::fps25};
    const auto encoded = encode(p25, Label{1, 2, 3, 4}, 0x12345678U);
    CHECK(encoded.ok());
    const auto decoded = decode(encoded.packet);
    CHECK(decoded.ok());
    CHECK(decoded.label.hour == 1 && decoded.label.minute == 2);
    CHECK(decoded.label.second == 3 && decoded.label.frame == 4);
    CHECK(decoded.sequence == 0x12345678U);

    CHECK(encode(Profile{static_cast<Rate>(99)}, Label{}, 0).error ==
          Error::bad_profile);
    CHECK(validate(p25, Label{24, 0, 0, 0}) == Error::bad_label);
    CHECK(validate(p25, Label{0, 0, 0, 25}) == Error::frame_out_of_range);

    const Profile drop{Rate::fps2997_drop};
    CHECK(validate(drop, Label{0, 1, 0, 0}) == Error::drop_frame_hole);
    CHECK(validate(drop, Label{0, 1, 0, 1}) == Error::drop_frame_hole);
    CHECK(validate(drop, Label{0, 1, 0, 2}) == Error::none);
    CHECK(validate(drop, Label{0, 10, 0, 0}) == Error::none);

    auto damaged = encoded.packet;
    damaged[10] ^= 1U;
    CHECK(decode(damaged).error == Error::checksum_mismatch);
    const std::array<std::uint8_t, packet_size - 1> short_packet{};
    CHECK(decode(short_packet).error == Error::bad_packet_size);
    damaged = encoded.packet;
    damaged[0] ^= 1U;
    CHECK(decode(damaged).error == Error::bad_magic);
    damaged = encoded.packet;
    damaged[2] = 2;
    CHECK(decode(damaged).error == Error::unsupported_version);
    damaged = encoded.packet;
    damaged[4] = 1;
    CHECK(decode(damaged).error == Error::reserved_bits);

    const RecoveryPolicy policy{100, 1, 2};
    Synchronizer sync(policy);
    CHECK(sync.ingest(sample(p25, Label{0, 0, 0, 0}, 10), 1).disposition ==
          Disposition::accepted);
    const auto gap = sync.ingest(sample(p25, Label{0, 0, 0, 2}, 12), 2);
    CHECK(gap.error == Error::none);
    CHECK(gap.disposition == Disposition::accepted_with_gap);
    CHECK(gap.missed_frames == 1);
    CHECK(sync.ingest(sample(p25, Label{0, 0, 0, 2}, 12), 3).error ==
          Error::duplicate_sequence);

    const auto regression =
        sync.ingest(sample(p25, Label{0, 0, 0, 1}, 11), 4);
    CHECK(regression.error == Error::sequence_regression);
    CHECK(regression.state == LockState::recovering);
    const auto relocked =
        sync.ingest(sample(p25, Label{0, 0, 0, 2}, 12), 5);
    CHECK(relocked.disposition == Disposition::relocked);
    CHECK(relocked.current && relocked.current->sequence == 12);

    Synchronizer discontinuity(policy);
    discontinuity.ingest(sample(p25, Label{0, 0, 0, 0}, 1), 1);
    CHECK(discontinuity.ingest(sample(p25, Label{0, 0, 5, 0}, 2), 2).error ==
          Error::timecode_discontinuity);
    CHECK(discontinuity.ingest(sample(p25, Label{0, 0, 5, 1}, 3), 3)
              .disposition == Disposition::relocked);

    Synchronizer stale(RecoveryPolicy{5, 1, 2});
    stale.ingest(sample(p25, Label{0, 0, 0, 0}, 1), 0);
    CHECK(stale.ingest(sample(p25, Label{0, 0, 0, 1}, 2), 6).error ==
          Error::stale_input);
    CHECK(stale.ingest(sample(p25, Label{0, 0, 0, 2}, 3), 7).disposition ==
          Disposition::relocked);

    Synchronizer wrap(policy);
    CHECK(wrap.ingest(sample(p25, Label{23, 59, 59, 24}, 0xffffffffU), 1)
              .disposition == Disposition::accepted);
    CHECK(wrap.ingest(sample(p25, Label{0, 0, 0, 0}, 0), 2).error ==
          Error::none);

    Synchronizer arrival(policy);
    arrival.ingest(sample(p25, Label{0, 0, 0, 0}, 1), 5);
    CHECK(arrival.ingest(sample(p25, Label{0, 0, 0, 1}, 2), 5).error ==
          Error::arrival_not_increasing);

    std::cout << (failures == 0 ? "CHECK PASS " : "CHECK FAIL ")
              << checks - failures << '/' << checks << '\n';
    return failures == 0 ? 0 : 1;
}
