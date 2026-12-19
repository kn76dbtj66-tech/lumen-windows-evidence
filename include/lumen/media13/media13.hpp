#pragma once
// LUMEN media13 umbrella: edges & shape (gradient operators, Canny,
// LoG/DoG zero-crossings, Moore contours, Douglas-Peucker, convex hull,
// min-area rect, Hu moments, Hough lines/segments, suggest-only edge
// plan), segmentation (Otsu single/multi-level, adaptive thresholding,
// SLIC superpixels in CIELAB+xy with connectivity enforcement, region
// adjacency + greedy merging, flood fill, mask scoring), lossless
// compression (entropy, PackBits, length-limited canonical Huffman,
// PNG-style predictive filters incl. Paeth, hash-chain LZ77, measured
// suggest-only plan) and fiducial markers / calibration targets (binary
// square markers with CRC + orientation corners, dictionary distance,
// homography perspective rendering, quad detection with nearest-codeword
// decoding, checkerboard/dot-grid targets). Demo/virtual only: no
// camera/PTZ, capture, decoder, encoder, display/projector/LED/DMX/
// network output — plans and suggestions are never auto-applied.
#include "lumen/media13/compression.hpp"
#include "lumen/media13/edges.hpp"
#include "lumen/media13/markers.hpp"
#include "lumen/media13/superpixel.hpp"
