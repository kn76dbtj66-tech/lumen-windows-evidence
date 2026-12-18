// converse12 tests: aspect, spatial, units, coordination,
// scalar delta, epistemic modality.
#include "lumen/converse12/converse12.hpp"

#include <cmath>
#include <cstdio>
#include <string>

using namespace lumen::converse12;

static int checks = 0, failures = 0;
static void check(bool ok, const char* name) {
    ++checks;
    if (!ok) { ++failures; std::printf("FAIL: %s\n", name); }
}
static bool near(double a, double b) { return std::fabs(a - b) < 1e-6; }
static const Quantity* findDim(const UnitReport& r, Dimension d) {
    for (auto& q : r.items) if (q.dim == d) return &q;
    return nullptr;
}
static const SpatialExpr* findRel(const SpatialReport& r, SpatialRel rel) {
    for (auto& e : r.items) if (e.rel == rel) return &e;
    return nullptr;
}
static bool hasItem(const CoordReport& r, const std::string& s) {
    for (auto& i : r.items) if (i == s) return true;
    return false;
}
static bool hasExcluded(const CoordReport& r, const std::string& s) {
    for (auto& i : r.excluded) if (i == s) return true;
    return false;
}

int main() {
    // ---- utils
    check(foldText("Perché È così") == "perche e cosi", "fold accents");
    check(trim("  x \n") == "x", "trim");
    check(unescapeField(escapeField("a\tb,c\\d")) ==
              std::optional<std::string>("a\tb,c\\d"), "escape roundtrip");
    check(!unescapeField("bad\\x"), "unescape rejects bad");
    check(clamp01(-1) == 0 && clamp01(2) == 1, "clamp01");
    check(containsPhrase("alcuni wash", "alcuni"), "phrase match");
    check(!containsPhrase("qualcuni", "alcuni"), "phrase boundary");
    {
        std::string s = withChecksum("body\t1\n");
        check(stripChecksum(s) == std::optional<std::string>("body\t1\n"),
              "checksum roundtrip");
        s[0] = 'X';
        check(!stripChecksum(s), "checksum tamper rejected");
    }
    check(parseWordNumber("tre") == std::optional<long long>(3), "word tre");
    check(parseDecimal("2,5") && near(*parseDecimal("2,5"), 2.5),
          "decimal comma");
    check(parseDecimal("2.5") && near(*parseDecimal("2.5"), 2.5),
          "decimal point");
    check(parseDecimal("-10") && near(*parseDecimal("-10"), -10), "negative");
    check(!parseDecimal("21:30"), "clock not decimal");
    check(!parseDecimal("wash"), "non-number rejected");

    // ---- aspect
    {
        auto r = analyzeAspect("Già fatto, il wash è acceso");
        check(r.completed && r.kind == AspectKind::Completed, "gia fatto");
        check(r.doNotReexecute, "completed do not reexecute");
    }
    {
        auto r = analyzeAspect("Non ancora, devo finire il patch");
        check(r.notYet && r.kind == AspectKind::NotYet, "non ancora");
        check(!r.still && !r.repeated, "non ancora not still/again");
    }
    {
        auto r = analyzeAspect("Il wash è ancora acceso");
        check(r.still && !r.repeated, "ancora acceso still");
    }
    {
        auto r = analyzeAspect("Fallo ancora");
        check(r.repeated && !r.still, "fallo ancora again");
    }
    check(analyzeAspect("Fallo di nuovo").repeated, "di nuovo");
    check(analyzeAspect("Do it again").repeated, "again EN");
    check(analyzeAspect("Sta salendo piano").ongoing, "sta salendo");
    check(analyzeAspect("La cue sta cambiando").ongoing, "progressive generic");
    check(analyzeAspect("The fade is fading").ongoing, "is fading");
    check(analyzeAspect("Di solito apriamo col blu").habitual, "di solito");
    check(analyzeAspect("Usually we open blue").habitual, "usually");
    check(analyzeAspect("Vorrei alzare il wash").intended, "vorrei intended");
    check(!analyzeAspect("Non voglio alzare il wash").intended,
          "non voglio not intended");
    check(analyzeAspect("Faremo il buio dopo").future, "faremo future");
    check(analyzeAspect("We will blackout later").future, "will future");
    check(analyzeAspect("Fallo subito").instant, "subito instant");
    check(analyzeAspect("Do it right now").instant, "right now instant");
    check(analyzeAspect("Non è fatto").notYet, "non e fatto not yet");
    check(!analyzeAspect("Non è fatto").completed, "non fatto not completed");
    check(analyzeAspect("Already done").completed, "already done EN");
    check(analyzeAspect("Not yet").notYet, "not yet EN");
    check(analyzeAspect("Still on").still, "still on EN");
    {
        auto r = analyzeAspect("Già fatto ma non ancora verificato");
        check(r.conflicting && r.needsClarification, "aspect conflict");
        check(r.doNotReexecute, "conflict still do not reexecute");
    }
    check(analyzeAspect("Alza il wash").kind == AspectKind::Unspecified,
          "plain imperative unspecified aspect");
    check(analyzeAspect("Alza il wash").confidence == 0.0,
          "no marker no confidence");

    // ---- spatial
    {
        auto r = analyzeSpatial("Metti lo spot a sinistra");
        check(findRel(r, SpatialRel::Left) != nullptr, "sinistra found");
        check(r.mirrorAmbiguous && r.needsFrameClarification,
              "bare left mirror ambiguous");
    }
    {
        auto r = analyzeSpatial("A sinistra del palco");
        auto* e = findRel(r, SpatialRel::Left);
        check(e && e->frame == RefFrame::Stage, "stage left frame");
        check(!r.mirrorAmbiguous, "stage left unambiguous");
        check(r.items.size() == 1, "consumed span no double left");
    }
    {
        auto r = analyzeSpatial("Stage right, please");
        auto* e = findRel(r, SpatialRel::Right);
        check(e && e->frame == RefFrame::Stage, "stage right EN");
    }
    {
        auto r = analyzeSpatial("Sinistra del pubblico");
        auto* e = findRel(r, SpatialRel::Left);
        check(e && e->frame == RefFrame::Audience, "audience left frame");
    }
    {
        auto r = analyzeSpatial("House left");
        auto* e = findRel(r, SpatialRel::Left);
        check(e && e->frame == RefFrame::Audience, "house left frame");
    }
    {
        auto r = analyzeSpatial("Alla mia sinistra");
        auto* e = findRel(r, SpatialRel::Left);
        check(e && e->frame == RefFrame::Speaker, "my left frame");
    }
    {
        auto r = analyzeSpatial("A sinistra del wash");
        auto* e = findRel(r, SpatialRel::Left);
        check(e && e->frame == RefFrame::Fixture, "left of fixture frame");
        check(e && e->landmark == "wash", "fixture landmark");
    }
    {
        auto r = analyzeSpatial("Sopra la truss");
        auto* e = findRel(r, SpatialRel::Above);
        check(e && e->landmark == "truss", "sopra landmark");
    }
    check(findRel(analyzeSpatial("Sotto il palco"), SpatialRel::Below),
          "sotto below");
    check(findRel(analyzeSpatial("Dietro il fondale"), SpatialRel::Behind),
          "dietro behind");
    check(findRel(analyzeSpatial("Davanti al cantante"), SpatialRel::Front),
          "davanti front");
    check(findRel(analyzeSpatial("In front of the singer"),
                  SpatialRel::Front), "in front EN");
    {
        auto r = analyzeSpatial("Vicino al wash");
        auto* e = findRel(r, SpatialRel::Near);
        check(e && e->vague, "vicino vague");
        check(e && e->landmark == "wash", "vicino landmark");
    }
    check(findRel(analyzeSpatial("Lontano dal palco"), SpatialRel::Far),
          "lontano far");
    {
        auto r = analyzeSpatial("Tra il wash e lo spot");
        auto* e = findRel(r, SpatialRel::Between);
        check(e && e->landmark == "wash", "tra between landmark");
    }
    check(analyzeSpatial("Tra 5 minuti").items.empty(),
          "tra time not spatial");
    check(findRel(analyzeSpatial("Al centro del palco"), SpatialRel::Center),
          "al centro");
    check(findRel(analyzeSpatial("Ai lati"), SpatialRel::Edge), "ai lati");
    check(findRel(analyzeSpatial("Upstage"), SpatialRel::Upstage),
          "upstage");
    check(findRel(analyzeSpatial("Downstage"), SpatialRel::Downstage),
          "downstage");
    check(analyzeSpatial("Right now").items.empty(), "right now not spatial");
    check(analyzeSpatial("Alza il wash").items.empty(), "no spatial plain");

    // ---- units
    {
        auto r = analyzeQuantities("Metti al 50%");
        auto* q = findDim(r, Dimension::Percent);
        check(q && near(q->value, 50) && near(q->siValue, 0.5),
              "percent attached SI");
        check(q && !q->outOfRange, "50 percent in range");
    }
    {
        auto r = analyzeQuantities("Cinquanta percento");
        auto* q = findDim(r, Dimension::Percent);
        check(q && near(q->value, 50), "word number percent");
    }
    {
        auto r = analyzeQuantities("50 per cento");
        check(findDim(r, Dimension::Percent) != nullptr, "per cento");
    }
    {
        auto r = analyzeQuantities("Al 150%");
        auto* q = findDim(r, Dimension::Percent);
        check(q && q->outOfRange && r.anyOutOfRange, "150 percent range");
    }
    {
        auto r = analyzeQuantities("Valore dmx 200");
        auto* q = findDim(r, Dimension::DmxValue);
        check(q && near(q->value, 200), "dmx preceding unit");
    }
    {
        auto r = analyzeQuantities("300 dmx");
        auto* q = findDim(r, Dimension::DmxValue);
        check(q && q->outOfRange, "dmx 300 out of range");
    }
    {
        auto r = analyzeQuantities("Metti a 200");
        check(r.items.size() == 1 && r.items[0].ambiguousUnit,
              "bare number ambiguous unit");
        check(r.needsUnitClarification, "bare number needs clarification");
    }
    check(analyzeQuantities("Accendi il wash 3").items.empty(),
          "fixture id not quantity");
    check(analyzeQuantities("Cue 12").items.empty(), "cue id not quantity");
    check(analyzeQuantities("Alle 21:30").items.empty(),
          "clock not quantity");
    {
        auto r = analyzeQuantities("Ruota di 90 gradi");
        auto* q = findDim(r, Dimension::Angle);
        check(q && near(q->siValue, 1.5707963267948966), "degrees to rad");
    }
    {
        auto r = analyzeQuantities("A due metri dal palco");
        auto* q = findDim(r, Dimension::Length);
        check(q && near(q->siValue, 2.0), "due metri");
    }
    {
        auto r = analyzeQuantities("50 centimetri");
        auto* q = findDim(r, Dimension::Length);
        check(q && near(q->siValue, 0.5), "cm to m");
    }
    {
        auto r = analyzeQuantities("2,5 metri");
        auto* q = findDim(r, Dimension::Length);
        check(q && near(q->value, 2.5), "decimal comma metres");
    }
    {
        auto r = analyzeQuantities("Fade di 500 ms");
        auto* q = findDim(r, Dimension::Time);
        check(q && near(q->siValue, 0.5), "ms to s");
    }
    {
        auto r = analyzeQuantities("Bianco a 3200 kelvin");
        auto* q = findDim(r, Dimension::ColorTemp);
        check(q && near(q->value, 3200) && !q->outOfRange, "kelvin ok");
    }
    {
        auto r = analyzeQuantities("Bianco a 500 kelvin");
        auto* q = findDim(r, Dimension::ColorTemp);
        check(q && q->outOfRange, "kelvin too low");
    }
    {
        auto r = analyzeQuantities("Assorbe 2 kilowatt");
        auto* q = findDim(r, Dimension::Power);
        check(q && near(q->siValue, 2000), "kW to W");
    }
    {
        auto r = analyzeQuantities("A metà");
        auto* q = findDim(r, Dimension::Percent);
        check(q && near(q->value, 50), "meta percent");
    }
    {
        auto r = analyzeQuantities("Un quarto");
        auto* q = findDim(r, Dimension::Percent);
        check(q && near(q->value, 25), "un quarto percent");
    }
    {
        auto r = analyzeQuantities("Tre quarti");
        auto* q = findDim(r, Dimension::Percent);
        check(q && near(q->value, 75), "tre quarti percent");
    }
    check(near(percentToDmx(100), 255), "percent to dmx full");
    check(near(percentToDmx(50), 128), "percent to dmx half rounds");
    check(near(dmxToPercent(255), 100), "dmx to percent full");
    check(near(percentToDmx(150), 255), "percent to dmx clamps");
    {
        auto r = analyzeQuantities("Metti a 200 dmx", Dimension::Percent);
        auto* q = findDim(r, Dimension::DmxValue);
        check(q && q->convertible && !q->mismatch,
              "dmx vs percent convertible");
        auto conv = q ? convertQuantity(*q, Dimension::Percent)
                      : std::nullopt;
        check(conv && near(*conv, 200.0 * 100.0 / 255.0),
              "convert dmx to percent");
    }
    {
        auto r = analyzeQuantities("Metti a 90 gradi", Dimension::Percent);
        auto* q = findDim(r, Dimension::Angle);
        check(q && q->mismatch && r.anyMismatch, "angle vs percent mismatch");
        check(r.needsUnitClarification, "mismatch needs clarification");
        check(q && !convertQuantity(*q, Dimension::Percent),
              "angle not convertible to percent");
    }
    {
        auto r = analyzeQuantities("50% e 90 gradi");
        check(r.items.size() == 2, "two quantities");
    }

    // ---- coordination
    {
        auto r = analyzeCoordination("Alza il wash e lo spot");
        check(r.kind == CoordKind::And, "e coordination");
        check(hasItem(r, "wash") && hasItem(r, "spot"), "and items cleaned");
    }
    {
        auto r = analyzeCoordination("Wash, spot e beam");
        check(r.kind == CoordKind::And && r.items.size() == 3,
              "comma and list");
    }
    check(analyzeCoordination("Il wash è blu").kind == CoordKind::None,
          "copula not coordination");
    {
        auto r = analyzeCoordination("Alza il wash o lo spot");
        check(r.kind == CoordKind::Or && r.ambiguousOr, "plain or ambiguous");
        check(!r.needsClarification, "plain or low stakes no clarify");
    }
    check(analyzeCoordination("Alza il wash o lo spot", 0.9)
              .needsClarification,
          "plain or high stakes clarify");
    {
        auto r = analyzeCoordination("O il wash o lo spot");
        check(r.kind == CoordKind::ExclusiveOr && r.exclusive,
              "o...o exclusive");
        check(hasItem(r, "wash") && hasItem(r, "spot"), "o...o items");
    }
    {
        auto r = analyzeCoordination("Either the wash or the spot");
        check(r.kind == CoordKind::ExclusiveOr, "either or exclusive");
    }
    {
        auto r = analyzeCoordination("Sia il wash sia lo spot");
        check(r.kind == CoordKind::BothAnd, "sia sia both");
        check(hasItem(r, "wash") && hasItem(r, "spot"), "sia items");
    }
    {
        auto r = analyzeCoordination("Né il wash né lo spot");
        check(r.kind == CoordKind::NeitherNor && r.negated, "ne ne neither");
        check(hasExcluded(r, "wash") && hasExcluded(r, "spot"),
              "neither excluded");
    }
    {
        auto r = analyzeCoordination("Neither the wash nor the spot");
        check(r.kind == CoordKind::NeitherNor, "neither nor EN");
    }
    {
        auto r = analyzeCoordination("Alza tutti tranne il wash");
        check(r.kind == CoordKind::Except, "tranne except");
        check(hasExcluded(r, "wash"), "except excluded wash");
    }
    {
        auto r = analyzeCoordination("All except the wash");
        check(r.kind == CoordKind::Except && hasExcluded(r, "wash"),
              "except EN");
    }
    {
        auto r = analyzeCoordination("Alza il wash ma non lo spot");
        check(r.kind == CoordKind::ButNot, "ma non but-not");
        check(hasItem(r, "wash") && hasExcluded(r, "spot"),
              "but-not item and excluded");
    }
    {
        auto r = analyzeCoordination("Usa il wash invece di lo spot");
        check(r.kind == CoordKind::Instead, "invece di instead");
        check(hasExcluded(r, "spot"), "instead excluded");
    }
    check(analyzeCoordination("Alza il wash").kind == CoordKind::None,
          "single item no coordination");

    // ---- delta
    {
        auto r = analyzeDelta("Alza del 10%", 50.0);
        check(r.kind == DeltaKind::Relative && r.direction == 1,
              "del percent relative up");
        check(r.ambiguousBasis, "del percent ambiguous basis");
        check(r.resultingIfRelative && near(*r.resultingIfRelative, 55),
              "relative reading 50+10% of 50");
        check(r.resultingIfPoints && near(*r.resultingIfPoints, 60),
              "points reading 50+10");
    }
    {
        auto r = analyzeDelta("Alza di 10 punti percentuali", 50.0);
        check(r.kind == DeltaKind::AdditivePoints, "punti percentuali");
        check(!r.ambiguousBasis, "points unambiguous");
        check(r.resulting && near(*r.resulting, 60), "points resulting");
    }
    {
        auto r = analyzeDelta("Metti al 50%");
        check(r.kind == DeltaKind::AbsoluteTarget, "al percent absolute");
        check(r.targetPercent && near(*r.targetPercent, 50), "target 50");
        check(!r.needsCurrentValue, "absolute needs no current");
    }
    {
        auto r = analyzeDelta("Abbassa al 20%", 80.0);
        check(r.kind == DeltaKind::AbsoluteTarget && r.direction == -1,
              "absolute down direction from current");
    }
    {
        auto r = analyzeDelta("Raddoppia", 30.0);
        check(r.kind == DeltaKind::Multiplicative, "raddoppia");
        check(r.factor && near(*r.factor, 2), "factor 2");
        check(r.resulting && near(*r.resulting, 60), "double resulting");
    }
    {
        auto r = analyzeDelta("Raddoppia", 80.0);
        check(r.resulting && near(*r.resulting, 100) && r.saturates,
              "double saturates at rail");
    }
    {
        auto r = analyzeDelta("Dimezza", 80.0);
        check(r.resulting && near(*r.resulting, 40), "halve resulting");
    }
    check(analyzeDelta("Raddoppia").needsCurrentValue,
          "multiplicative needs current");
    {
        auto r = analyzeDelta("Metti a metà", 80.0);
        check(r.kind == DeltaKind::AbsoluteTarget &&
                  r.targetPercent && near(*r.targetPercent, 50),
              "a meta absolute not halve");
    }
    {
        auto r = analyzeDelta("A zero");
        check(r.kind == DeltaKind::ToZero && r.resulting &&
                  near(*r.resulting, 0), "to zero");
    }
    {
        auto r = analyzeDelta("Al massimo");
        check(r.kind == DeltaKind::ToFull && r.resulting &&
                  near(*r.resulting, 100), "to full");
    }
    {
        auto r = analyzeDelta("Alza un po'");
        check(r.kind == DeltaKind::Vague && r.vague, "un po vague");
        check(r.direction == 1, "un po direction up");
    }
    {
        auto r = analyzeDelta("Abbassa leggermente");
        check(r.kind == DeltaKind::Vague && r.direction == -1,
              "leggermente vague down");
    }
    {
        auto r = analyzeDelta("Alza il wash");
        check(r.kind == DeltaKind::Vague, "bare raise vague amount");
    }
    {
        auto r = analyzeDelta("Raise by 10 percent", 50.0);
        check(r.kind == DeltaKind::Relative, "by percent relative EN");
    }
    {
        auto r = analyzeDelta("Set to 50 percent");
        check(r.kind == DeltaKind::AbsoluteTarget, "to percent absolute EN");
    }
    {
        auto r = analyzeDelta("Alza del 10%", 95.0);
        check(r.saturates, "relative near rail saturates points reading");
        check(r.resultingIfPoints && near(*r.resultingIfPoints, 100),
              "points reading railed");
    }
    check(analyzeDelta("Il wash è blu").kind == DeltaKind::None,
          "no delta plain statement");

    // ---- modality
    {
        auto r = analyzeModality("Certamente è pronto");
        check(r.level == Certainty::Certain && r.booster, "certamente");
        check(r.certainty > 0.9, "certamente high");
    }
    {
        auto r = analyzeModality("Probabilmente è pronto");
        check(r.level == Certainty::Probable && r.hedged, "probabilmente");
    }
    {
        auto r = analyzeModality("Forse è pronto");
        check(r.level == Certainty::Possible && r.hedged, "forse");
        check(near(r.certainty, 0.5), "forse calibrated half");
    }
    {
        auto r = analyzeModality("Dubito che sia pronto");
        check(r.level == Certainty::Doubtful, "dubito doubtful");
    }
    {
        auto r = analyzeModality("Non sono sicuro che sia pronto");
        check(r.negatedCertainty, "non sono sicuro negated");
        check(r.certainty < 0.5, "negated certainty low");
        check(!r.booster, "negated certainty no booster");
    }
    {
        auto r = analyzeModality("Sono sicuro che è pronto");
        check(r.level == Certainty::Certain, "sono sicuro certain");
        check(r.markers.size() == 1, "consumed span single marker");
    }
    {
        auto r = analyzeModality("Secondo me è pronto");
        check(r.hedged && r.level == Certainty::Probable, "secondo me");
    }
    {
        auto r = analyzeModality("Certamente, forse è pronto");
        check(r.conflicting, "booster plus hedge conflict");
    }
    {
        auto r = analyzeModality("Sei sicuro?");
        check(r.isQuestion, "sei sicuro question");
    }
    {
        auto r = analyzeModality("È pronto?");
        check(r.level == Certainty::Unknown, "plain question unknown");
    }
    check(analyzeModality("Forse è pronto", 0.9).requiresConfirmation,
          "low certainty high stakes confirm");
    check(!analyzeModality("Forse è pronto", 0.2).requiresConfirmation,
          "low certainty low stakes no confirm");
    check(!analyzeModality("Certamente è pronto", 0.9)
               .requiresConfirmation,
          "high certainty high stakes no confirm");
    check(analyzeModality("Alza il wash").level == Certainty::Unknown,
          "no marker unknown certainty");
    check(near(analyzeModality("Alza il wash").certainty, 0.5),
          "no marker neutral certainty");
    {
        auto r = analyzeModality("Maybe it is ready");
        check(r.hedged && r.level == Certainty::Possible, "maybe EN");
    }
    {
        auto r = analyzeModality("Impossibile, è spento");
        check(r.certainty < 0.1, "impossibile near zero");
    }

    std::printf("converse12: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
