#pragma once
// LUMEN media15 umbrella: computational geometry (polygon measures,
// ear-clipping + Delaunay triangulation, Voronoi cells, minimum
// enclosing circle, convex layers, closest pair), vector rasterization
// (AA thick strokes with caps/joins/dash, even-odd/nonzero polygon
// fill, Bezier/arc flattening, linear/radial/conic gradients),
// deconvolution & PSF (Gaussian/disk/motion/Airy/ring kernels,
// convolution, Richardson-Lucy, Wiener via FFT, step-edge blur
// estimation, suggest-only plan) and advanced keying/matting (screen
// estimation, soft chroma/luma/difference keys, spill suppression,
// alpha refine, garbage mattes, compositing, suggest-only plan).
// Demo/virtual only: no camera, capture, decoder, encoder,
// display/projector/LED/DMX/network output — plans and suggestions are
// never auto-applied.
#include "lumen/media15/deconvolution.hpp"
#include "lumen/media15/geometry.hpp"
#include "lumen/media15/keying.hpp"
#include "lumen/media15/raster.hpp"
