#pragma once
// LUMEN media16 umbrella: Spout/NDI frame-sharing MOCK (in-memory sender
// discovery, format negotiation, mailbox drop policies, tally,
// bandwidth/latency budgeting — no SDK, shared memory, GPU texture or
// network), invisible watermarking & steganalysis (LSB payload with
// header/CRC and keyed permutation, spread-spectrum mark + 32-bit message
// with correlation detection, attack simulation, chi-square analysis),
// exemplar texture synthesis (image quilting with min-cost seams,
// PatchMatch NNF + exact ground truth, autocorrelation/periodicity,
// tileability repair) and photometric stereo (normals/albedo from >=3 lit
// frames with robust rejection, relighting, normal maps, height
// integration). Demo/virtual only: no camera, capture, decoder, encoder,
// display/projector/LED/DMX/network output — plans and suggestions are
// never auto-applied.
#include "lumen/media16/photometric.hpp"
#include "lumen/media16/sharemock.hpp"
#include "lumen/media16/texture.hpp"
#include "lumen/media16/watermark.hpp"
