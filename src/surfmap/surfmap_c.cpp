#include "lumen/surfmap/surfmap_c.h"
#include "lumen/surfmap/surfmap.hpp"
extern "C" int lumen_surfmap_demo(double* out, int capacity) {
    if (!out || capacity < 7) return 0;
    using namespace lumen::surfmap;
    Surface s; s.id = "lumen-console-1"; s.name = "LUMEN Console"; s.manufacturer = "LUMEN";
    s.model = "Surface One"; s.connection = Connection::Ethernet;
    s.protocol_min = 1; s.protocol_max = 3; s.tags = {"console", "future"};
    Control fader; fader.id = "f1"; fader.name = "Grand Master"; fader.type = ControlType::MotorizedFader;
    fader.minimum = 0; fader.maximum = 100; fader.value = 80;
    fader.mapping = {Function::GrandMaster, "master"};
    fader.feedback = {"#22d3ee", "GM 80", 80};
    Control enc; enc.id = "e1"; enc.name = "Pan"; enc.type = ControlType::Encoder;
    enc.mapping = {Function::ProgrammerAttribute, "pan"};
    Control go; go.id = "go"; go.name = "GO"; go.type = ControlType::Button;
    go.mapping = {Function::CueGo, "cue-list-1"};
    s.pages = {Page{"main", "Main", {fader, enc, go}}};
    Registry reg; reg.add(s);
    const auto neg = negotiate(s, Connection::Ethernet, 2, 4);
    const auto enc_text = encode(s);
    const auto dec = decode(enc_text);
    out[0] = static_cast<double>(control_count(s));
    out[1] = valid(s) ? 1.0 : 0.0;
    out[2] = neg ? static_cast<double>(neg->version) : 0.0;
    out[3] = static_cast<double>(reg.search(SearchFilter{.text = "console"}).size());
    out[4] = fader.feedback.motor_position;
    out[5] = static_cast<double>(s.pages.size());
    out[6] = (dec && encode(*dec) == enc_text) ? 1.0 : 0.0;
    return 7;
}
