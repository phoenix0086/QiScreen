#include "latency_policy.h"
#include <cstdio>
#include <stdexcept>

static void Check(bool value,const char *message) { if(!value)throw std::runtime_error(message); }
int main() {
    using qiscreen::SkipObsoleteOutput;
    constexpr int64_t hz60 = 16667, hz30 = 33333;
    try {
        qiscreen::LatencyWindow window;
        Check(window.Snapshot().samples==0,"empty measurements remain unknown");
        for(int i=1;i<=100;++i)window.Add(i*1000);
        auto s=window.Snapshot();Check(s.p50Ms==50 && s.p95Ms==95 && s.maxMs==100,"percentile calculation");
        for(int i=0;i<120;++i)window.Add(1000);
        s=window.Snapshot();Check(s.samples==120 && s.maxMs==1,"old measurements expire with bounded storage");
        window.Add(-100);Check(window.Snapshot().samples==120,"invalid timestamps ignored");
        window.Reset();Check(window.Snapshot().p95Ms==-1,"mode changes clear prior window");

        Check(!SkipObsoleteOutput(false,100000,300000,900000,1000000,990000,hz60,5),"full-frame mode preserves output");
        Check(!SkipObsoleteOutput(true,100000,300000,900000,1000000,0,hz60,5),"never discard first frame");
        Check(!SkipObsoleteOutput(true,300000,300000,500000,1000000,990000,hz60,5),"always present latest frame even after a stall");
        Check(!SkipObsoleteOutput(true,100000,130000,980000,1000000,990000,hz60,2),"normal small pipeline lead is retained");
        Check(SkipObsoleteOutput(true,100000,300000,900000,1000000,990000,hz60,5),"obsolete decoded frames must not fill the display queue");
        Check(SkipObsoleteOutput(true,100000,110000,900000,1000000,990000,hz60,2),"old local backlog can be skipped when newer frames exist");
        Check(!SkipObsoleteOutput(true,100000,300000,900000,1000000,890000,hz60,5),"catch-up must not starve presentation");
        Check(!SkipObsoleteOutput(true,0,300000,900000,1000000,990000,hz60,5),"unknown timing preserves frames");
        Check(!SkipObsoleteOutput(true,100000,9000000,900000,1000000,990000,hz60,5),"clock discontinuity is not treated as backlog");
        // Regression: a healthy 30 Hz stream two frames behind was skipped by the fixed 50 ms limit.
        Check(!SkipObsoleteOutput(true,100000,166666,960000,1000000,967000,hz30,2),"healthy 30 Hz pipeline lead is retained");
        Check(SkipObsoleteOutput(true,100000,250000,860000,1000000,967000,hz30,4),"real 30 Hz backlog still catches up");
        Check(!SkipObsoleteOutput(true,100000,300000,900000,1000000,990000,hz60,1),"a single newer frame never causes a skip");

        qiscreen::FrameCadence cadence; cadence.Reset(hz60);
        for(int i=0;i<60;++i)cadence.Add(1000000+i*hz30);
        Check(cadence.IntervalUs()>30000 && cadence.IntervalUs()<36000,"cadence converges to the real 30 Hz sender");
        const int64_t before=cadence.IntervalUs();
        cadence.Add(1000000+59*hz30+2000000);Check(cadence.IntervalUs()==before,"idle desktop gaps do not distort cadence");
        cadence.Reset(1);Check(cadence.IntervalUs()==qiscreen::kMinFrameIntervalUs,"cadence is bounded");
        puts("PASS: bounded metrics and cadence-aware post-decode catch-up");return 0;
    } catch(const std::exception &e) { fprintf(stderr,"FAIL: %s\n",e.what());return 1; }
}
