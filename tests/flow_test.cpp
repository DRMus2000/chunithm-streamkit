// flow_test — regression checks for FlowWatcher's pause / retry policy.
#include <cassert>
#include <cstdio>
#include "flow.h"

using namespace csk;

int main() {
    Snapshot s{};
    // 结算后计数/分数残留：in_game 仍为真，但谱面活动已结束，必须允许重扫。
    s.in_game = true;
    s.chart_active = false;
    assert(!FlowShouldPause(s));

    // 真正在谱面内才暂停。
    s.chart_active = true;
    assert(FlowShouldPause(s));
    s.in_game = false;
    assert(!FlowShouldPause(s));

    // 旧配置没有 chart_active：永不因粘性 in_game 停扫。
    Snapshot legacy{};
    legacy.in_game = true;
    assert(!FlowShouldPause(legacy));

    // 暂停是有上限的租约，不能永久停摆。
    assert(FlowScanDue(true, false, 0) == false);                    // 已有对象：不扫
    assert(FlowScanDue(false, false, 0));                           // 无对象且未暂停：扫
    assert(!FlowScanDue(false, true, kFlowPausedLeaseMs - 1));      // 租约内：等
    assert(FlowScanDue(false, true, kFlowPausedLeaseMs));           // 租约到期：必须重试

    // 退避有下限、指数增长、封顶。
    assert(FlowNextRetryMs(0) == kFlowRetryMinMs);
    assert(FlowNextRetryMs(kFlowRetryMinMs) == 1000);
    assert(FlowNextRetryMs(8000) == 16000);
    assert(FlowNextRetryMs(20000) == kFlowRetryMaxMs);
    assert(FlowNextRetryMs(kFlowRetryMaxMs) == kFlowRetryMaxMs);

    std::puts("flow pause/lease/retry policy OK");
    return 0;
}
