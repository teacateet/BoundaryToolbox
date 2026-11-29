#pragma once
#include <cmath>
// 连续看清同一目标才开始，失去视线重新计时；一次报点最长沿用原版 MarkActor 的 5.5 秒。
namespace brt::team_spot {
struct Window {
    double began=-1, published=-1;
    bool Step(double now, double required, bool sightAndTarget) {
        if (!sightAndTarget || !std::isfinite(required) || required<=0 || required>60) {
            began=published=-1;
            return false;
        }
        if (began<0) began=now;
        if (now-began<required) return false;
        if (published<0) published=now;
        return now-published<5.5;
    }
};
}
