// stage3 tests: measurement tools, layers, views, print plot. No deps.
#include "lumen/stage3/measure.hpp"
#include "lumen/stage3/layers.hpp"
#include "lumen/stage3/views.hpp"
#include "lumen/stage3/print_plot.hpp"
#include <chrono>
#include <cmath>
#include <cstdio>
#include <string>
using namespace lumen::stage3;
static int checks = 0, fails = 0;
#define CHECK(cond, msg) do { ++checks; if (!(cond)) { ++fails; \
  std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, msg); } } while (0)
#define NEAR(a, b, tol, msg) CHECK(std::abs((a) - (b)) <= (tol), msg)
static bool contains(const std::string& s, const std::string& w) {
  return s.find(w) != std::string::npos;
}
static Aabb box(Vec3 mn, Vec3 mx) { Aabb b; b.expand(mn); b.expand(mx); return b; }

int main() {
  // ---- units: parse + format
  NEAR(*parseLengthM("3.5m"), 3.5, 1e-9, "parse metres");
  NEAR(*parseLengthM("350 cm"), 3.5, 1e-9, "parse cm");
  NEAR(*parseLengthM("2,5 m"), 2.5, 1e-9, "parse IT decimal comma");
  NEAR(*parseLengthM("10' 6\""), 10 * 0.3048 + 6 * 0.0254, 1e-9, "parse feet/inches symbols");
  NEAR(*parseLengthM("10ft 6in"), 3.2004, 1e-9, "parse ft/in words");
  NEAR(*parseLengthM("10' 6"), 3.2004, 1e-9, "bare number after feet = inches");
  NEAR(*parseLengthM("42"), 42, 1e-9, "bare number = metres");
  CHECK(!parseLengthM("abc"), "parse rejects garbage");
  CHECK(!parseLengthM(""), "parse rejects empty");
  CHECK(!parseLengthM("-3m"), "parse rejects negative by default");
  NEAR(*parseLengthM("-3m", true), -3, 1e-9, "parse negative when allowed");
  CHECK(!parseLengthM("3 furlongs"), "parse rejects unknown unit");
  CHECK(formatLength(3.5) == "3.50 m", "format metres");
  CHECK(formatLength(3.5, LengthUnit::Centimetre, 0) == "350 cm", "format cm");
  CHECK(formatLength(3.2004, LengthUnit::FootInch, 1) == "10' 6.0\"", "format ft/in");
  CHECK(formatLength(0.3048 * 5 + 0.0254 * 11.999, LengthUnit::FootInch, 1) == "6' 0.0\"",
        "format ft/in carries 12 inches");
  CHECK(contains(formatArea(12.5), "12.50 m"), "format area");
  CHECK(lengthUnitFromString("piedi") == LengthUnit::Foot, "IT unit alias");

  // ---- distance / polyline / area / angle / radius / clearance
  { auto d = measureDistance({0, 0, 0}, {3, 4, 0});
    NEAR(d.lengthM, 5, 1e-9, "3-4-5 distance");
    NEAR(d.horizontalM, 3, 1e-9, "horizontal component");
    NEAR(d.verticalM, 4, 1e-9, "vertical component");
    NEAR(d.slopeDeg, 53.13010235, 1e-6, "slope angle");
    NEAR(measureDistance({0,0,0},{0,0,5}).bearingDeg, 0, 1e-9, "bearing +Z = 0");
    NEAR(measureDistance({0,0,0},{-5,0,0}).bearingDeg, 90, 1e-9, "bearing -X = 90 CW from above");
    NEAR(measureDistance({0,0,0},{0,0,-5}).bearingDeg, 180, 1e-9, "bearing -Z = 180");
    NEAR(measureDistance({0,0,0},{5,0,0}).bearingDeg, 270, 1e-9, "bearing +X = 270"); }
  { auto p = measurePolyline({{0,0,0},{3,0,0},{3,0,4}});
    NEAR(p.totalM, 7, 1e-9, "polyline total");
    CHECK(p.segmentLengthsM.size() == 2, "polyline segments");
    NEAR(p.closureErrorM, 5, 1e-9, "polyline closure error");
    auto closed = measurePolyline({{0,0,0},{2,0,0},{2,0,2},{0,0,2}}, true);
    NEAR(closed.totalM, 8, 1e-9, "closed polyline perimeter");
    NEAR(closed.closureErrorM, 0, 1e-9, "closed polyline no closure error"); }
  { auto a = measureArea({{0,0,0},{4,0,0},{4,0,3},{0,0,3}}, OrthoView::Top);
    NEAR(a.areaM2, 12, 1e-9, "rectangle area top view");
    NEAR(a.perimeterM, 14, 1e-9, "rectangle perimeter");
    NEAR(a.centroid.x, 2, 1e-9, "area centroid x");
    NEAR(a.centroid.z, 1.5, 1e-9, "area centroid z");
    CHECK(a.valid && !a.selfIntersecting, "rectangle valid");
    auto bow = measureArea({{0,0,0},{2,0,2},{2,0,0},{0,0,2}}, OrthoView::Top);
    CHECK(bow.selfIntersecting, "bow-tie self-intersection detected");
    CHECK(!measureArea({{0,0,0},{1,0,0}}).valid, "area needs 3 points"); }
  NEAR(measureAngleDeg({1,0,0}, {0,0,0}, {0,1,0}), 90, 1e-9, "right angle");
  NEAR(measureSignedAngleDeg({1,0,0}, {0,0,0}, {0,0,-1}, OrthoView::Top), 90, 1e-9,
       "signed angle CCW in top view (upstage = screen up)");
  { auto r = measureRadius({1,0,0}, {0,0,1}, {-1,0,0});
    CHECK(r.valid, "radius valid");
    NEAR(r.radiusM, 1, 1e-9, "unit circumradius");
    NEAR(r.center.length(), 0, 1e-9, "circumcenter at origin");
    NEAR(r.circumferenceM, 6.283185307, 1e-9, "circumference");
    CHECK(!measureRadius({0,0,0},{1,0,0},{2,0,0}).valid, "collinear radius invalid"); }
  { auto c = measureClearance(box({0,0,0},{1,1,1}), box({3,0,0},{4,1,1}));
    NEAR(c.gapM, 2, 1e-9, "clearance gap");
    CHECK(!c.overlapping, "clearance not overlapping");
    auto o = measureClearance(box({0,0,0},{2,2,2}), box({1,0,0},{3,2,2}));
    CHECK(o.overlapping, "clearance overlap detected");
    NEAR(o.overlapDepthM, 1, 1e-9, "overlap depth min axis");
    NEAR(o.gapM, 0, 1e-9, "overlap gap zero"); }
  NEAR(pointToSegmentM({1,1,0}, {0,0,0}, {2,0,0}), 1, 1e-9, "point-segment distance");
  { int seg = -1;
    NEAR(pointToPolylineM({3,1,2}, {{0,0,0},{3,0,0},{3,0,4}}, &seg), 1, 1e-9,
         "point-polyline distance");
    CHECK(seg == 1, "point-polyline segment index"); }
  { auto lv = measureLevel({0, 6.5, 0}, 0.4);
    NEAR(lv.deltaFromDatumM, 6.1, 1e-9, "level above deck datum");
    CHECK(lv.aboveDatum, "level above flag"); }

  // ---- measurement book + tape
  { MeasurementBook book;
    Measurement m; m.kind = MeasureKind::Distance; m.points = {{0,0,0},{3,0,4}};
    auto id = book.add(m);
    CHECK(id.has_value(), "book add");
    CHECK(book.find(*id)->label == "M1", "auto label");
    NEAR(book.find(*id)->primaryValue, 5, 1e-9, "derived value refreshed");
    CHECK(book.find(*id)->display == "5.00 m", "display formatted");
    Measurement bad; bad.kind = MeasureKind::Area; bad.points = {{0,0,0}};
    std::string err;
    CHECK(!book.add(bad, &err) && !err.empty(), "book rejects invalid with error");
    Measurement dup = m; dup.id = *id;
    CHECK(!book.add(dup), "book rejects duplicate id");
    CHECK(book.setLocked(*id, true), "lock measurement");
    CHECK(!book.remove(*id), "locked measurement refuses removal");
    book.clearUnlocked();
    CHECK(book.all().size() == 1, "clearUnlocked keeps locked");
    CHECK(book.search("dist").size() == 1, "search by kind");
    NEAR(book.totalLengthM(), 5, 1e-9, "total length");
    std::string js = book.toJson();
    MeasurementBook back;
    CHECK(back.fromJson(js, &err), "book json roundtrip parses");
    CHECK(back.all().size() == 1 && back.all()[0].locked, "book json keeps lock");
    NEAR(back.all()[0].primaryValue, 5, 1e-9, "derived value recomputed after load");
    CHECK(!back.fromJson("{nope", &err), "book json rejects garbage");
    CHECK(back.all().size() == 1, "failed load leaves book untouched"); }
  { TapeMeasure tape;
    tape.begin(MeasureKind::Polyline);
    CHECK(tape.addPoint({0,0,0}), "tape add");
    CHECK(!tape.addPoint({0,0,0}), "tape rejects duplicate click");
    tape.addPoint({3,0,0});
    NEAR(tape.previewValue({3,0,4}), 7, 1e-9, "tape rubber-band preview");
    CHECK(tape.undoPoint() && tape.points().size() == 1, "tape undo point");
    CHECK(tape.redoPoint() && tape.points().size() == 2, "tape redo point");
    auto done = tape.finish("cable run");
    CHECK(done && done->label == "cable run", "tape finish");
    CHECK(tape.state() == TapeState::Idle, "tape back to idle");
    tape.begin(MeasureKind::Angle);
    tape.addPoint({1,0,0}); tape.addPoint({0,0,0});
    CHECK(!tape.canFinish(), "angle needs 3 points");
    tape.cancel();
    CHECK(tape.points().empty(), "tape cancel clears"); }

  // ---- dimension annotations + chain
  { auto d = dimensionAnnotation({0,0}, {4,0}, +1);
    NEAR(d.lengthM, 4, 1e-9, "dimension length");
    CHECK(d.label == "4.00 m", "dimension label");
    NEAR(d.lineA.y, 0.6, 1e-9, "dimension offset left of a->b");
    CHECK(!d.arrowsOutside && d.arrowA.size() == 3, "arrows inside for long dimension");
    NEAR(d.arrowA[0].x, d.lineA.x, 1e-9, "arrow tip at extension line");
    auto flipped = dimensionAnnotation({4,0}, {0,0}, +1);
    NEAR(flipped.labelAngleDeg, 0, 1e-9, "label angle readable when reversed");
    auto shortDim = dimensionAnnotation({0,0}, {0.2,0}, +1);
    CHECK(shortDim.arrowsOutside, "short dimension arrows flipped outside");
    auto d3 = dimensionAnnotation3d({0,0,0}, {0,0,-6}, OrthoView::Top);
    NEAR(d3.lengthM, 6, 1e-9, "3d dimension projected length"); }
  { auto chain = chainDimensions({6, 0, 3, 3.001, -3}, 2.0, true);
    CHECK(chain.stationsM.size() == 4, "chain sorts + dedupes close stations");
    CHECK(chain.bays.size() == 3, "chain bays");
    NEAR(chain.bays[0].lengthM, 3, 1e-9, "chain bay length");
    CHECK(chain.overall.has_value(), "chain overall dimension");
    NEAR(chain.overall->lengthM, 9, 1e-9, "chain overall length");
    CHECK(chain.overall->lineA.y > chain.bays[0].lineA.y, "overall dimension outside bays"); }

  // ---- calibration / rulers / grid / snap
  { auto cal = calibrateScale({0,0}, {200,0}, 4.0);
    CHECK(cal.valid, "calibration valid");
    NEAR(cal.pxPerMetre, 50, 1e-9, "px per metre");
    NEAR(pxToMetres(cal, 100), 2, 1e-9, "px to metres");
    NEAR(metresToPx(cal, 2), 100, 1e-9, "metres to px");
    CHECK(!calibrateScale({0,0},{0,0}, 4).valid, "degenerate calibration rejected");
    CHECK(!calibrateScale({0,0},{10,0}, 0).valid, "zero known length rejected"); }
  NEAR(niceStepM(50, 48), 1, 1e-9, "nice step 50px/m -> 1m");
  NEAR(niceStepM(500, 48), 0.1, 1e-9, "nice step zoomed in");
  NEAR(niceStepM(5, 48), 10, 1e-9, "nice step zoomed out");
  { auto ticks = rulerTicks(0, 5, 50);
    int majors = 0; for (auto& t : ticks) if (t.major) ++majors;
    CHECK(majors == 6, "ruler major ticks 0..5m");
    CHECK(ticks.front().label == "0.0 m" || contains(ticks.front().label, "0"),
          "ruler tick labelled");
    auto grid = gridLines(-1, 1, 0.25, 4);
    CHECK(grid.size() == 9, "grid lines count");
    int majorGrid = 0; for (auto& g : grid) if (g.major) ++majorGrid;
    CHECK(majorGrid == 3, "grid major every 4 (at -1,0,1)"); }
  { MeasureSnapSettings s; s.gridM = 0.25; s.thresholdM = 0.2; s.useAngle = false;
    Vec3 snapped = snapMeasurePoint({1.1, 0, -2.05}, std::nullopt, OrthoView::Top, s);
    NEAR(snapped.x, 1.0, 1e-9, "snap to grid x");
    NEAR(snapped.z, -2.0, 1e-9, "snap to grid z (top view plane)");
    MeasureSnapSettings a; a.useGrid = false; a.angleStepDeg = 45; a.thresholdM = 0.5;
    Vec3 ang = snapMeasurePoint({1, 0, -0.9}, Vec3{0,0,0}, OrthoView::Top, a);
    NEAR(ang.x, -ang.z, 1e-9, "angle snap to 45 degrees in plan"); }

  // ---- layers
  { LayerStack st = LayerStack::standard();
    CHECK(st.layerCount() == 8, "standard stack layers");
    CHECK(!st.canUndo(), "standard stack construction not undoable");
    const Layer* fixtures = st.findByName("fixtures");
    CHECK(fixtures && fixtures->kind == LayerKind::Fixtures, "find layer ci");
    std::string err;
    Layer dup; dup.name = "FIXTURES";
    CHECK(!st.addLayer(dup, &err), "duplicate layer name rejected");
    Layer extra; extra.name = "Pyro"; extra.kind = LayerKind::Custom;
    auto pyro = st.addLayer(extra);
    CHECK(pyro.has_value() && st.layerCount() == 9, "add custom layer");
    CHECK(st.undo() && st.layerCount() == 8, "undo add layer");
    CHECK(st.redo() && st.layerCount() == 9, "redo add layer");

    LayerItem item; item.objectId = 101; item.layerId = fixtures->id;
    item.label = "101"; item.kind = "fixture"; item.bounds = box({-1,5,-1},{1,6,1});
    CHECK(st.assignItem(item), "assign item");
    LayerItem orphan; orphan.objectId = 102; orphan.layerId = 9999;
    CHECK(!st.assignItem(orphan), "assign to missing layer rejected");
    CHECK(st.isItemVisible(101) && st.isItemPickable(101), "item visible+pickable");
    CHECK(st.setLocked(fixtures->id, true), "lock fixtures layer");
    CHECK(st.isItemVisible(101) && !st.isItemPickable(101), "locked layer not pickable");
    CHECK(contains(explainItemState(st, 101), "locked"), "explain locked state");
    st.setLocked(fixtures->id, false);
    CHECK(st.setOpacity(fixtures->id, 1.7), "opacity set");
    NEAR(st.find(fixtures->id)->opacity01, 1, 1e-9, "opacity clamped");
    st.setOpacity(fixtures->id, 0);
    CHECK(!st.isItemVisible(101), "opacity 0 hides items");
    st.setOpacity(fixtures->id, 1);

    CHECK(st.solo(fixtures->id), "solo fixtures");
    CHECK(st.visibleItems().size() == 1, "solo shows only its items");
    CHECK(st.applyBuiltinPreset("focus"), "builtin focus preset");
    CHECK(st.findByName("Truss")->visible == false, "focus hides truss");
    CHECK(st.findByName("Stage")->visible == true, "focus keeps stage");
    CHECK(!st.applyBuiltinPreset("nonsense"), "unknown builtin preset rejected");
    st.showAll();
    CHECK(st.savePreset("Mine"), "save preset");
    st.hideAll();
    CHECK(st.visibleItems().empty(), "hide all");
    CHECK(st.applyPreset("mine"), "apply preset ci");
    CHECK(st.visibleItems().size() == 1, "preset restores visibility");

    auto ordered = st.layersInDrawOrder();
    std::uint64_t bottom = ordered.front()->id;
    CHECK(st.moveLayer(bottom, +1), "move layer up");
    CHECK(st.layersInDrawOrder()[1]->id == bottom, "draw order updated");
    CHECK(!st.moveLayer(st.layersInDrawOrder().back()->id, +1), "move past top refused");

    auto copy = st.duplicateLayer(fixtures->id, true);
    CHECK(copy.has_value(), "duplicate layer");
    CHECK(st.itemCount(*copy) == 1, "duplicate copies items");
    CHECK(st.mergeLayers(*copy, fixtures->id), "merge layers");
    CHECK(st.itemCount(fixtures->id) == 2, "merge moves items");
    CHECK(!st.removeLayer(fixtures->id, fixtures->id), "remove with self fallback refused");
    const Layer* stage = st.findByName("Stage");
    CHECK(st.removeLayer(*pyro, stage->id), "remove layer with fallback");

    auto diags = st.validate();
    bool sawEmpty = false;
    for (auto& d : diags) if (d.code == "empty-layer") sawEmpty = true;
    CHECK(sawEmpty, "validate reports empty layers");

    std::string js = st.toJson();
    LayerStack back;
    CHECK(back.fromJson(js, &err), "layer json roundtrip");
    CHECK(back.layerCount() == st.layerCount(), "layer json count");
    CHECK(back.itemCount(fixtures->id) == 2, "layer json items");
    CHECK(back.presetNames().size() == 1, "layer json presets");
    CHECK(!back.fromJson("[]", &err), "layer json rejects non-object");

    auto sug = suggestLayerFor(st, "moving head", "Spot 101");
    CHECK(sug.layerId == fixtures->id && sug.confidence01 > 0.8, "AI suggest fixture layer");
    auto sug2 = suggestLayerFor(st, "venue wall", "");
    CHECK(sug2.layerName == "Venue", "AI suggest venue layer");
    auto sug3 = suggestLayerFor(st, "mystery object", "");
    CHECK(sug3.layerId == 0 && sug3.confidence01 < 0.5, "AI suggest low confidence unknown");
    LayerIntent intent; intent.kind = LayerIntentKind::SetVisible;
    intent.layerId = fixtures->id; intent.flag = false; intent.confidence01 = 0.3;
    CHECK(!applyLayerIntent(st, intent).applied, "low-confidence intent not applied");
    CHECK(st.find(fixtures->id)->visible, "low-confidence intent left state untouched");
    intent.confidence01 = 0.9; intent.rationale = "hide fixtures for rig check";
    auto res = applyLayerIntent(st, intent);
    CHECK(res.applied && !st.find(fixtures->id)->visible, "validated intent applied");
    CHECK(st.undo() && st.find(fixtures->id)->visible, "intent application undoable"); }

  // ---- views
  CHECK(orthoViewFromString("pianta") == OrthoView::Top, "IT view name pianta");
  CHECK(orthoViewFromString("prospetto") == OrthoView::Front, "IT view name prospetto");
  { Viewport vp; vp.widthPx = 1000; vp.heightPx = 600;
    vp.state.view = OrthoView::Top; vp.state.center = {0,0,0}; vp.setScale(50);
    Vec2 px = vp.worldToScreen({2, 0, -1}); // +x right, upstage up
    NEAR(px.x, 600, 1e-9, "world->screen x");
    NEAR(px.y, 250, 1e-9, "world->screen upstage is up");
    Vec3 back = vp.screenToWorld(px);
    NEAR(back.x, 2, 1e-9, "screen->world roundtrip x");
    NEAR(back.z, -1, 1e-9, "screen->world roundtrip z");
    Vec2 cursor{700, 200};
    Vec2 before = vp.screenToPlane(cursor);
    vp.zoomAtPx(cursor, 2.0);
    Vec2 after = vp.screenToPlane(cursor);
    NEAR(before.x, after.x, 1e-9, "zoom at cursor keeps world point x");
    NEAR(before.y, after.y, 1e-9, "zoom at cursor keeps world point y");
    NEAR(vp.state.scalePxPerM, 100, 1e-9, "zoom doubled scale");
    vp.setScale(1e9);
    NEAR(vp.state.scalePxPerM, Viewport::kMaxScale, 1e-9, "scale clamped max");
    vp.setScale(50); vp.centerOn({0,0,0});
    vp.panByPx(50, 0); // drag right: centre moves -x by 1m
    NEAR(vp.state.center.x, -1, 1e-9, "pan drag direction");
    vp.fitBounds(box({-5,0,-3},{5,4,3}), 0);
    NEAR(vp.state.scalePxPerM, 100, 1e-6, "fit bounds scale (1000px/10m)");
    auto rect = vp.visiblePlaneRect();
    CHECK(rect.first.x <= -5 && rect.second.x >= 5, "visible rect covers fitted bounds"); }
  { ScaleBar bar = computeScaleBar(50, 160);
    CHECK(bar.totalPx <= 200 && bar.totalM > 0, "scale bar fits target");
    NEAR(bar.segmentM * bar.segments, bar.totalM, 1e-9, "scale bar segments sum");
    CHECK(contains(bar.label, "m"), "scale bar labelled"); }
  NEAR(*audienceDirectionDeg(OrthoView::Top), 180, 1e-9, "audience below plan");
  NEAR(*audienceDirectionDeg(OrthoView::Left), 90, 1e-9, "audience right in left view");
  CHECK(!audienceDirectionDeg(OrthoView::Front), "audience toward viewer in front view");
  { auto panes = splitPanes(SplitLayout::Quad, 1000, 600, 4);
    CHECK(panes.size() == 4, "quad panes");
    NEAR(panes[1].x, 502, 1e-9, "quad pane offset with gap");
    CHECK(paneAtPoint(panes, {100, 100}) == 0, "pane hit test");
    CHECK(paneAtPoint(panes, {500, 100}) == -1, "gap hit test misses");
    CHECK(defaultPaneViews(SplitLayout::Quad)[3] == OrthoView::Isometric, "quad default views");
    auto three = splitPanes(SplitLayout::ThreeMainLeft, 1000, 600, 0);
    CHECK(three.size() == 3 && three[0].h == 600, "three-pane main full height"); }
  { ClipSettings clip; clip.enabled = true; clip.axis = 1; clip.positionM = 3;
    CHECK(clipKeepsPoint(clip, {0,2,0}, OrthoView::Front), "clip keeps below plane");
    CHECK(!clipKeepsPoint(clip, {0,4,0}, OrthoView::Front), "clip drops above plane");
    auto clipped = clipBounds(clip, box({-1,0,-1},{1,6,1}));
    CHECK(clipped && clipped->max.y == 3, "clip bounds truncates");
    CHECK(!clipBounds(clip, box({-1,4,-1},{1,6,1})), "fully clipped bounds empty");
    CHECK(clipKeepsBounds(clip, box({-1,2,-1},{1,6,1}), OrthoView::Front),
          "straddling bounds kept"); }
  { ViewBook book;
    book.addStandardViews(box({-6,0,-4},{6,7,4}));
    CHECK(book.all().size() == 6, "standard views added");
    const ViewState* top = book.find("top (pianta)");
    CHECK(top && top->view == OrthoView::Top, "find standard top view ci");
    CHECK(top->scalePxPerM > 0, "standard view fitted scale");
    ViewState custom; custom.name = "FOH"; custom.view = OrthoView::Front;
    custom.hiddenLayerIds = {3, 4}; custom.clip.enabled = true; custom.clip.positionM = 5;
    CHECK(book.save(custom), "save custom view");
    CHECK(book.duplicate("FOH", "FOH 2"), "duplicate view");
    CHECK(!book.duplicate("FOH", "FOH 2"), "duplicate name clash refused");
    CHECK(book.rename("FOH 2", "FOH wide"), "rename view");
    CHECK(book.search("foh").size() == 2, "search views");
    std::string js = book.toJson();
    ViewBook back; std::string err;
    CHECK(back.fromJson(js, &err), "view json roundtrip");
    const ViewState* foh = back.find("FOH");
    CHECK(foh && foh->hiddenLayerIds.size() == 2 && foh->clip.enabled,
          "view json keeps layers+clip");
    CHECK(book.remove("FOH wide"), "remove view"); }
  { ViewHistory hist;
    ViewState a; a.name = "A"; ViewState b; b.name = "B"; ViewState c; c.name = "C";
    hist.push(a); hist.push(a); // dedupe
    CHECK(hist.size() == 1, "history dedupes identical push");
    hist.push(b); hist.push(c);
    CHECK(hist.back()->name == "B", "history back");
    CHECK(hist.back()->name == "A", "history back again");
    CHECK(!hist.back().has_value(), "history back exhausted");
    CHECK(hist.forward()->name == "B", "history forward");
    ViewState d; d.name = "D";
    hist.push(d); // drops forward branch (C)
    CHECK(!hist.canForward() && hist.current()->name == "D", "history push drops forward"); }

  // ---- print plot
  NEAR(paperMm(PaperSize::A3, Orientation::Landscape).w, 420, 1e-9, "A3 landscape width");
  NEAR(paperMm(PaperSize::A4, Orientation::Portrait).h, 297, 1e-9, "A4 portrait height");
  CHECK(paperSizeFromString("tabloid") == PaperSize::Tabloid, "paper name parse");
  { auto fit = fitScaleDenominator(12, 8, 400, 257); // A3-ish drawing area
    CHECK(fit && *fit == 50, "12x8m on A3 fits 1:50");
    CHECK(!fitScaleDenominator(500, 300, 400, 257), "huge venue does not fit 1:500");
    NEAR(freeFitDenominator(10, 5, 500, 500), 20, 1e-9, "free fit denominator"); }
  { auto tiles = planTiles(30, 20, 400, 257, 50, 10);
    // tile = 20m x 12.85m, overlap 0.5m -> 2x2
    CHECK(tiles.cols == 2 && tiles.rows == 2 && tiles.pageCount() == 4, "tile plan 2x2");
    Vec2 origin = tiles.tileOriginM(1, 0, {-15, -10});
    NEAR(origin.x, -15 + 19.5, 1e-9, "tile origin accounts overlap");
    auto one = planTiles(10, 6, 400, 257, 50);
    CHECK(one.pageCount() == 1, "small plot single tile"); }
  { LayerStack st = LayerStack::standard();
    const Layer* fixtures = st.findByName("Fixtures");
    const Layer* truss = st.findByName("Truss");
    const Layer* meas = st.findByName("Measurements");
    std::vector<PlotItem> items = {
        {101, "101", "fixture", {-3, 6, -2}, 0.2, fixtures->id, "Mode 3 · 1.001"},
        {102, "102", "fixture", {3, 6, -2}, 0.2, fixtures->id, "Mode 3 · 1.017"},
        {201, "LX1", "truss", {0, 6.4, -2}, 3.0, truss->id, ""},
        {301, "hidden-note", "annotation", {0, 0, 0}, 0.2, meas->id, ""},
    };
    PlotSheet sheet;
    sheet.title.showTitle = "Tour <Live> & Co";
    sheet.title.venue = "Arena";
    sheet.title.drawnBy = "Antonio";
    sheet.cropMarks = true;
    std::vector<Measurement> ms;
    Measurement m; m.kind = MeasureKind::Distance; m.points = {{-3,6,-2},{3,6,-2}};
    ms.push_back(m);
    std::string svg = renderPlotSvg(sheet, items, &st, &ms);
    CHECK(contains(svg, "<svg"), "svg root");
    CHECK(contains(svg, "Tour &lt;Live&gt; &amp; Co"), "svg xml escaping");
    CHECK(contains(svg, "101") && contains(svg, "LX1"), "svg item labels");
    CHECK(!contains(svg, "hidden-note"), "non-printable layer excluded from svg");
    CHECK(contains(svg, "6.00 m"), "svg measurement label");
    CHECK(contains(svg, "AUDIENCE"), "svg audience arrow");
    CHECK(contains(svg, "Scale 1:"), "svg title block scale");
    CHECK(contains(svg, "Fixtures (2)"), "svg legend with counts");
    CHECK(contains(svg, "LUMEN"), "svg title block brand");
    std::string svg2 = renderPlotSvg(sheet, items, &st, &ms);
    CHECK(svg == svg2, "svg deterministic");
    auto diags = validatePlot(sheet, items, &st);
    bool offSheet = false;
    for (auto& d : diags) if (d.code == "off-sheet") offSheet = true;
    CHECK(!offSheet, "auto-fit keeps items on sheet");
    PlotSheet tiny = sheet; tiny.labelTextMm = 1.0;
    bool tinyText = false;
    for (auto& d : validatePlot(tiny, items, &st)) if (d.code == "tiny-text") tinyText = true;
    CHECK(tinyText, "validate flags tiny text");
    PlotSheet fixed = sheet; fixed.scaleDenominator = 10; // way too big for A3
    bool off2 = false;
    for (auto& d : validatePlot(fixed, items, &st)) if (d.code == "off-sheet") off2 = true;
    CHECK(off2, "validate flags off-sheet at fixed scale");
    std::vector<PlotItem> clash = {
        {1, "A1", "fixture", {0, 6, 0}, 0.2, fixtures->id, ""},
        {2, "A2", "fixture", {0.05, 6, 0}, 0.2, fixtures->id, ""}};
    bool overlap = false;
    PlotSheet clashSheet = sheet; clashSheet.scaleDenominator = 100;
    for (auto& d : validatePlot(clashSheet, clash, &st))
      if (d.code == "label-overlap") overlap = true;
    CHECK(overlap, "validate flags overlapping labels");
    std::string csv = scheduleCsv(items, &st);
    CHECK(contains(csv, "label,kind,layer,x_m,y_m,z_m,detail"), "csv header");
    CHECK(contains(csv, "101,fixture,Fixtures,-3.000,6.000,-2.000"), "csv row");
    std::string summary = plotSummaryText(sheet, items, &st);
    CHECK(contains(summary, "Items on sheet: 3 of 4"), "summary counts printable");
    auto set = makeSheetSet(sheet, true);
    CHECK(set.sheets.size() == 4, "sheet set with iso");
    CHECK(set.sheets[0].title.sheetNumber == "A-101" &&
          set.sheets[3].title.sheetNumber == "A-104", "sheet numbering");
    CHECK(contains(set.indexText, "A-102"), "sheet index text"); }

  // ---- benchmark: 5000 items layer filter + SVG render (perf budget smoke)
  { LayerStack st = LayerStack::standard();
    const Layer* fixtures = st.findByName("Fixtures");
    std::vector<PlotItem> items;
    for (int i = 0; i < 5000; ++i) {
      PlotItem it; it.objectId = std::uint64_t(i + 1);
      it.label = std::to_string(i + 1); it.kind = "fixture";
      it.position = {-25 + (i % 100) * 0.5, 6, -10 + (i / 100) * 0.4};
      it.layerId = fixtures->id;
      items.push_back(it);
      LayerItem li; li.objectId = it.objectId; li.layerId = fixtures->id;
      li.bounds = box(it.position, it.position);
      st.assignItem(li);
    }
    auto t0 = std::chrono::steady_clock::now();
    auto vis = st.visibleItems();
    PlotSheet sheet; sheet.title.showTitle = "Bench";
    std::string svg = renderPlotSvg(sheet, items, &st);
    auto t1 = std::chrono::steady_clock::now();
    double ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
    std::printf("stage3 bench: 5000 items visible+svg %.1f ms, svg %zu bytes\n", ms,
                svg.size());
    CHECK(vis.size() == 5000, "bench visible items");
    CHECK(ms < 2000, "bench within 2s budget"); }

  std::printf("stage3: %d checks, %d fails\n", checks, fails);
  return fails ? 1 : 0;
}
