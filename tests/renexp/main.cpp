#include "lumen/renexp/renexp.hpp"

#include <iostream>
#include <string>

namespace {

int checks = 0;
int passed = 0;

#define CHECK(condition)                                                       \
    do {                                                                       \
        ++checks;                                                              \
        if (condition) {                                                       \
            ++passed;                                                          \
        } else {                                                               \
            std::cerr << "FAIL line " << __LINE__ << ": " << #condition       \
                      << '\n';                                                 \
        }                                                                      \
    } while (false)

} // namespace

int main() {
    using namespace lumen::renexp;

    ExportSettings settings;
    settings.resolution = {1280U, 720U};
    settings.format = ExportFormat::Png;
    settings.quality = 85;
    settings.filenameTemplate = "{project}_{frame:04}.{ext}";
    CHECK(validate(settings).ok);

    const TemplateResult filename =
        renderFilenameTemplate(settings.filenameTemplate, "show", 7,
                               settings.format);
    CHECK(filename.ok);
    CHECK(filename.value == "show_0007.png");

    ExportSettings badTemplate = settings;
    badTemplate.filenameTemplate = "{unknown}";
    CHECK(!validate(badTemplate).ok);

    ExportPreset preset;
    preset.name = "Studio \"A\"";
    preset.settings = settings;
    preset.fpsNumerator = 24000U;
    preset.fpsDenominator = 1001U;
    const PresetEncodeResult encoded = encodePreset(preset);
    CHECK(encoded.ok);
    const PresetDecodeResult decoded = decodePreset(encoded.data);
    CHECK(decoded.ok);
    CHECK(decoded.preset.name == preset.name);
    CHECK(decoded.preset.settings.filenameTemplate ==
          preset.settings.filenameTemplate);
    CHECK(decoded.preset.settings.resolution.width == 1280U);
    CHECK(decoded.preset.fpsNumerator == 24000U);
    CHECK(!decodePreset("{\"version\":2}").ok);

    ExportQueue queue;
    ExportJobSpec still;
    still.id = "still-1";
    still.details = StillImageSpec{settings, 12};
    CHECK(queue.enqueue(still).ok);

    ExportJobSpec sequence;
    sequence.id = "sequence-1";
    sequence.details = VideoSequenceSpec{settings, 10, 12, 24U, 1U};
    CHECK(queue.enqueue(sequence).ok);
    CHECK(queue.find("sequence-1")->totalUnits == 3U);

    std::string startedId;
    CHECK(queue.startNext(&startedId));
    CHECK(startedId == "still-1");
    CHECK(queue.updateProgress("still-1", 1U).ok);
    CHECK(queue.find("still-1")->status == JobStatus::Completed);
    CHECK(queue.find("still-1")->progressFraction() == 1.0);

    CHECK(queue.startNext(&startedId));
    CHECK(startedId == "sequence-1");
    CHECK(queue.updateProgress("sequence-1", 1U).ok);
    CHECK(!queue.updateProgress("sequence-1", 0U).ok);
    CHECK(queue.requestCancel("sequence-1").ok);
    CHECK(queue.find("sequence-1")->status == JobStatus::CancelRequested);
    CHECK(queue.acknowledgeCancel("sequence-1").ok);
    CHECK(queue.find("sequence-1")->status == JobStatus::Cancelled);

    CHECK(!queue.enqueue(sequence).ok);
    CHECK(!queue.startNext());

    std::cout << "CHECK PASS " << passed << '/' << checks << '\n';
    return passed == checks ? 0 : 1;
}
