#include "Planning.h"
#include <numeric>

namespace tp
{
std::array<int, 128> liteNoteRanks (juce::int64 seed)
{
    // juce::Random rather than <random>: the same seed gives the same notes on every platform
    std::array<int, 128> ranks;
    std::iota (ranks.begin(), ranks.end(), 0);
    juce::Random rng (seed);
    for (int i = 127; i > 0; --i)
        std::swap (ranks[(size_t) i], ranks[(size_t) rng.nextInt (i + 1)]);
    return ranks;
}

juce::Array<int> liteNotes (const juce::Array<int>& all, int perOctave, const std::array<int, 128>& ranks)
{
    if (perOctave <= 0)
        return all;
    perOctave = juce::jmin (perOctave, 12);
    auto rank = [&] (int n) { return ranks[(size_t) juce::jlimit (0, 127, n)]; };
    auto byRank = [&] (int a, int b) { return rank (a) < rank (b); };

    juce::Array<int> out;
    for (int i = 0; i < all.size();)
    {
        // `all` is ascending: one octave (C..B) at a time
        std::vector<int> octave;
        const int oct = all[i] / 12;
        for (; i < all.size() && all[i] / 12 == oct; ++i)
            octave.push_back (all[i]);

        std::vector<int> picked;
        for (int part = 0; part < perOctave; ++part)
        {
            const int lo = part * 12 / perOctave, hi = (part + 1) * 12 / perOctave;
            int best = -1;
            for (auto n : octave)
                if (n % 12 >= lo && n % 12 < hi && (best < 0 || byRank (n, best)))
                    best = n;
            if (best >= 0)
                picked.push_back (best);
        }
        // a range that covers only part of the octave: the rest of the picks from its other notes
        std::vector<int> rest;
        for (auto n : octave)
            if (std::find (picked.begin(), picked.end(), n) == picked.end())
                rest.push_back (n);
        std::sort (rest.begin(), rest.end(), byRank);
        for (size_t k = 0; picked.size() < (size_t) perOctave && k < rest.size(); ++k)
            picked.push_back (rest[k]);
        for (auto n : picked)
            out.add (n);
    }
    out.sort();
    return out;
}

void applyLite (RunSettings& s, int perOctave)
{
    if (perOctave <= 0)
        return;
    s.liteNotesPerOctave = perOctave;
    s.noteStep = 1;
    s.liteLayers = 1;
    s.liteLegatoIntervals = 3;
    s.legatoGapsMs = liteLegatoGaps (s.legatoGapsMs);
}

juce::Array<int> liteLayers (int numLayers, int count)
{
    juce::Array<int> out;
    count = count <= 0 ? numLayers : juce::jmin (count, numLayers);
    for (int d = (numLayers - count + 1) / 2, k = 0; k < count; ++d, ++k)
        out.add (d);
    return out;
}

std::vector<double> liteLegatoGaps (std::vector<double> gaps)
{
    std::sort (gaps.begin(), gaps.end());
    std::vector<double> out;
    for (int i = (int) gaps.size() - 1; i >= 0; i -= 2)
        out.insert (out.begin(), gaps[(size_t) i]);
    return out;
}

juce::Array<int> legatoIntervalsFor (int note, const ArticulationPlan& p, const RunSettings& s)
{
    juce::Array<int> all = s.legatoIntervals, out;
    all.sort();
    if (s.legatoUnison && p.playable.contains (note))
        out.add (0);
    auto reaches = [&] (int i) { return p.playable.contains (note + i); };
    const int n = s.liteLegatoIntervals;
    if (n <= 0 || all.size() <= n)
    {
        for (auto i : all)
            if (reaches (i))
                out.add (i);
        return out;
    }
    // juce::Random again (the same intervals on every platform); one stream per note
    juce::Random rng (s.liteSeed * 128 + juce::jlimit (0, 127, note));
    rng.nextInt(); // neighbouring seeds start close together
    for (int part = 0; part < n; ++part)
    {
        // the part's intervals that stay inside the range (none near its top: the part is skipped)
        juce::Array<int> options;
        for (int k = part * all.size() / n; k < (part + 1) * all.size() / n; ++k)
            if (reaches (all[k]))
                options.add (all[k]);
        const int pick = rng.nextInt (juce::jmax (1, options.size())); // drawn either way: later parts keep their draw
        if (! options.isEmpty())
            out.add (options[pick]);
    }
    return out;
}

juce::Array<int> selectNotes (const juce::Array<int>& all, const RunSettings& s, const std::array<int, 128>& liteRanks)
{
    if (s.liteNotesPerOctave > 0)
        return liteNotes (all, s.liteNotesPerOctave, liteRanks);
    juce::Array<int> notes;
    for (int k = 0; k < all.size(); k += juce::jmax (1, s.noteStep))
        notes.add (all[k]);
    if (! all.isEmpty() && notes.getLast() != all.getLast())
        notes.add (all.getLast()); // always include the top note
    return notes;
}

void attachSine (ArticulationPlan& p, const SineInstrument* inst, DynamicsSource userDynSource, PlanNotes& notes)
{
    if (inst == nullptr)
        return;
    const auto label = "#" + juce::String (p.art.index) + " " + p.art.name;
    const SineArticulation* byKs = p.keyswitch >= 0 ? inst->byKeyswitch (p.keyswitch) : nullptr;
    const SineArticulation* byTitle = inst->byTitle (p.art.name);
    const SineArticulation* s = nullptr;

    if (byKs != nullptr && (byTitle == nullptr || byTitle == byKs))
    {
        s = byKs;
        if (byTitle == nullptr)
            notes.warnings.add (label + ": keyswitch " + noteName (p.keyswitch) + " plays '" + byKs->title
                                + "' in SINE. Check the name in the preset.");
    }
    else if (byTitle != nullptr && byTitle->keyswitch >= 0)
    {
        // the player has this articulation on another key: trust the player
        notes.log.add (label + ": keyswitch " + (p.keyswitch >= 0 ? noteName (p.keyswitch) : juce::String ("-")) + " -> "
                       + noteName (byTitle->keyswitch) + " (SINE's '" + byTitle->title + "'"
                       + (byKs != nullptr ? "; " + noteName (p.keyswitch) + " plays '" + byKs->title + "'" : juce::String()) + ")");
        p.keyswitch = byTitle->keyswitch;
        s = byTitle;
    }
    if (s == nullptr)
    {
        notes.warnings.add (label + ": not in SINE (keyswitch "
                            + (p.keyswitch >= 0 ? noteName (p.keyswitch) : juce::String ("-")) + ")");
        return;
    }
    p.hasSine = true;
    p.sine = *s;

    if (! s->dynamics.isEmpty() && s->dynamics != p.art.dynamics)
    {
        notes.warnings.add (label + ": layers " + p.art.dynamics.joinIntoString (" ") + " in the preset, "
                            + s->dynamics.joinIntoString (" ") + " in SINE. Using SINE's.");
        p.art.dynamics = s->dynamics;
    }
    if (userDynSource == DynamicsSource::autoDetect)
    {
        p.dynSource = s->modwheelDynamics ? DynamicsSource::cc1 : DynamicsSource::velocity;
        notes.log.add (label + ": dynamics -> " + toString (p.dynSource) + " (from SINE)");
    }
    if (s->roundRobins != p.art.roundRobins)
        notes.warnings.add (label + ": " + juce::String (p.art.roundRobins) + " round robins in the preset, "
                            + juce::String (s->roundRobins) + " in SINE");
    if (s->randomRR)
        notes.log.add (label + ": random round robins");
    if (s->legato != p.art.legato)
        notes.warnings.add (label + ": legato " + (s->legato ? "on" : "off") + " in SINE, "
                            + (p.art.legato ? "on" : "off") + " in the preset");
}

LegatoChainShape legatoChainShape (const ArticulationPlan& p, const RunSettings& s)
{
    LegatoChainShape c;
    c.roundRobins = p.expectedRoundRobins() > 0 ? p.expectedRoundRobins() : juce::jmax (1, p.art.roundRobins);
    const int R = c.roundRobins;
    const int cycles = 1 + juce::jmax (0, s.legatoRRConfirm);
    if (R <= 1)
        c.transitions = 2; // up and down once
    else if (R % 2 == 0)
    {
        c.bothStarts = true;
        c.transitions = R * cycles;
    }
    else
        c.transitions = 2 * R * cycles;
    return c;
}

double legatoRenderUnits (const ArticulationPlan& p, const RunSettings& s, int notes, double gapMs)
{
    // reset pause + release tail (typically ~1 s) + the notes + the capture after the last one
    const double sec = (p.resetPauseMs (s.legatoResetPauseMs) + 1000.0 + notes * gapMs + s.legatoCaptureMs) / 1000.0;
    return sec / 1.2;
}

double legatoJobUnits (const ArticulationPlan& p, int note, const RunSettings& s)
{
    const auto shape = legatoChainShape (p, s);
    const auto intervals = legatoIntervalsFor (note, p, s);
    double u = 0;
    for (auto& cell : p.legatoCells)
        for (auto i : intervals)
        {
            if (! p.playable.contains (note + i))
                continue;
            const int starts = shape.bothStarts && i != 0 ? 2 : 1;
            double chain = 0;
            // one render per chain length (verified by the next, longer one); the last is rendered until identical
            for (int k = 0; k <= shape.transitions; ++k)
                chain += (k == shape.transitions ? 2.0 : 1.0) * legatoRenderUnits (p, s, k + 1, cell.gapMs);
            // the single-note render is shared by every interval starting on the same note
            u += starts * chain;
        }
    return juce::jmax (1.0, u);
}

int legatoJobTransitions (const ArticulationPlan& p, int note, const RunSettings& s)
{
    const auto shape = legatoChainShape (p, s);
    int n = 0;
    for (auto i : legatoIntervalsFor (note, p, s))
        if (p.playable.contains (note + i))
            n += (shape.bothStarts && i != 0 ? 2 : 1) * shape.transitions;
    return n * (int) p.legatoCells.size();
}

int legatoZoneVelocity (int lo, int hi)
{
    if (lo <= 1 && hi >= 127)
        return 100;
    return juce::jlimit (1, 127, (lo + hi + 1) / 2);
}

std::vector<LegatoCell> buildLegatoCells (const ArticulationPlan& p, const RunSettings& s)
{
    std::vector<SineLegatoZone> zones;
    if (p.hasSine && ! p.sine.legatoZones.empty())
        zones = p.sine.legatoZones;
    else
    {
        SineLegatoZone z;
        z.type = "Legato";
        zones.push_back (z);
    }

    // note-on spacings are whole blocks (every note-on starts a processBlock call), so the gap that
    // decides the speed zone is the block-aligned one
    const double blockMs = s.blockSize * 1000.0 / s.sampleRate;
    auto aligned = [&] (double ms) { return juce::jmax (1.0, std::round (ms / blockMs)) * blockMs; };
    auto inSpeed = [] (const SineLegatoZone& z, double g) { return g >= z.speedLoMs && (z.speedHiMs < 0 || g < z.speedHiMs); };

    std::vector<std::pair<int, int>> velocityRanges;
    for (auto& z : zones)
        if (std::find (velocityRanges.begin(), velocityRanges.end(), std::make_pair (z.velocityLo, z.velocityHi)) == velocityRanges.end())
            velocityRanges.emplace_back (z.velocityLo, z.velocityHi);
    std::sort (velocityRanges.begin(), velocityRanges.end());

    std::vector<LegatoCell> cells;
    for (auto [lo, hi] : velocityRanges)
    {
        std::vector<double> gaps;
        for (auto g : s.legatoGapsMs)
            gaps.push_back (aligned (g));
        // every speed zone of this velocity range must be played at least once
        for (auto& z : zones)
        {
            if (z.velocityLo != lo || z.velocityHi != hi)
                continue;
            if (std::none_of (gaps.begin(), gaps.end(), [&] (double g) { return inSpeed (z, g); }))
            {
                const double want = z.speedHiMs < 0 ? z.speedLoMs + juce::jmax (200.0, z.speedLoMs) : 0.5 * (z.speedLoMs + z.speedHiMs);
                double g = aligned (juce::jmax (40.0, want));
                // alignment may push it out of a narrow zone: step inwards
                for (int i = 0; i < 64 && ! inSpeed (z, g); ++i)
                    g += g < z.speedLoMs ? blockMs : -blockMs;
                if (inSpeed (z, g))
                    gaps.push_back (g);
            }
        }
        std::sort (gaps.begin(), gaps.end());
        gaps.erase (std::unique (gaps.begin(), gaps.end(), [] (double a, double b) { return std::abs (a - b) < 1e-6; }), gaps.end());
        for (auto g : gaps)
        {
            LegatoCell c;
            c.velocity = legatoZoneVelocity (lo, hi);
            c.gapMs = g;
            c.type = "unassigned";
            for (auto& z : zones)
                if (z.velocityLo == lo && z.velocityHi == hi && inSpeed (z, g))
                {
                    c.type = z.type;
                    c.typeId = z.typeId;
                    break;
                }
            cells.push_back (c);
        }
    }
    return cells;
}

} // namespace tp
