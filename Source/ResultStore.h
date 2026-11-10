#pragma once

#include "RunTypes.h"

namespace tp
{
// Thread-safe sink for hits from all render workers, plus the JSON exporter.
class ResultStore
{
public:
    void reset (std::vector<ArticulationPlan> plans, const RunSettings&, const Instrument&, const Collection&);

    // one finished job = one articulation x one note: all its hits and per-layer RR series
    void addJob (int planIdx, std::vector<Hit>&& hits, std::vector<Series>&& series);
    void addLegatoJob (int planIdx, std::vector<LegatoHit>&& transitions);
    void log (const juce::String& line);
    juce::StringArray drainLog();

    // progress is counted in jobs (the number of hits is only known once each RR cycle closes)
    int64_t totalJobs() const { return total; }
    int64_t doneJobs() const { return done.load(); }
    int64_t hitsRendered() const { return hitCount.load(); }
    // bumps whenever results arrive: the GUI repaints its table only when this changed
    uint64_t revision() const { return rev.load(); }

    // what the GUI's table shows per articulation; cached, recomputed only after the plan got new results
    struct PlanSummary
    {
        int64_t done = 0, total = 0;
        juce::String rr;                                              // e.g. "5" or "3-5" (detected RR cycle length)
        double median = std::numeric_limits<double>::quiet_NaN();     // primary onset method, NaN if none yet
        double legatoMedian = std::numeric_limits<double>::quiet_NaN(); // legato primary over all valid transitions
    };
    PlanSummary summaryFor (int planIdx) const;   // an empty summary for an index outside the run
    int64_t doneJobsFor (int planIdx) const { return summaryFor (planIdx).done; }
    int64_t totalJobsFor (int planIdx) const { return summaryFor (planIdx).total; }
    juce::String rrSummaryFor (int planIdx) const { return summaryFor (planIdx).rr; }
    double medianPrimaryFor (int planIdx) const { return summaryFor (planIdx).median; }
    double medianLegatoFor (int planIdx) const { return summaryFor (planIdx).legatoMedian; }
    int64_t legatoTransitionsFor (int planIdx) const;

    struct PluginInfo
    {
        juce::String name, manufacturer, version, fileOrIdentifier;
        int latencySamples = 0;
        int numOutputChannels = 0;
        juce::String stateFile; // saved plugin state used for this run
    };
    void setPluginInfo (const PluginInfo& p) { plugin = p; }
    void addWarning (const juce::String& w);
    void setResolvedDynamics (int planIdx, DynamicsSource); // result of a worker's auto-detection
    // the player's own configuration (SINE state), exported for reference
    void setSineInfo (const SineState&, const juce::StringArray& notes);
    // the determinism check's result; forcedNever: it switched the run to RR reset Never
    void setDeterminism (const juce::var& result, bool forcedNever);

    juce::var toJson() const;
    juce::Result writeJson (const juce::File&) const;

private:
    int64_t totalJobsForLocked (size_t planIdx) const;
    juce::String rrSummaryLocked (size_t planIdx) const;
    double medianPrimaryLocked (size_t planIdx) const;
    double medianLegatoLocked (size_t planIdx) const;
    void resultsChanged (size_t planIdx); // marks the plan's summary stale (lock held)
    juce::var legatoJson (size_t planIdx, juce::StringArray& warningsOut) const;
    juce::var sineJson() const;

    mutable juce::CriticalSection lock;
    std::vector<ArticulationPlan> plans;
    std::vector<std::vector<Hit>> hits;
    std::vector<std::vector<Series>> series;
    std::vector<std::vector<LegatoHit>> legato;
    SineState sine;
    juce::StringArray sineNotes;
    juce::var determinism;
    std::vector<int64_t> jobsDonePer;
    RunSettings settings;
    juce::String instrumentName, instrumentGroup, collectionName, collectionSource, vendor;
    PluginInfo plugin;
    juce::StringArray warnings, pendingLog;
    juce::Time startedAt;
    int64_t total = 0;
    std::atomic<int64_t> done { 0 }, hitCount { 0 };
    std::atomic<uint64_t> rev { 0 };
    mutable std::vector<PlanSummary> summaries;
    mutable std::vector<char> summaryStale;
};

} // namespace tp
