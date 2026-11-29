#include "../PostMatch.hpp"
#include <cassert>
#include <iostream>
#include <string>

bool SendRoomLifecycleEvent(const std::string&, const std::string&);
std::string HostRoomId = "qa-room", HostToken = "qa-only";
bool IsServerShutdownRequested() { return true; }

int main(int argc, char** argv) {
    assert(argc == 2);
    brt::postmatch::Drain drain;
    drain.Observe(100, 0);
    assert(drain.Begin() && !drain.Begin());
    drain.Observe(3000, 0);
    assert(!drain.Drained(12000));
    drain.Observe(4000, 1);
    drain.Observe(4500, 0);
    drain.Observe(5000, 0);
    assert(!drain.Drained(13000));
    drain.Observe(6500, 0);
    assert(!drain.Drained(11999) && drain.Drained(12000));
    drain.Observe(7000, 1);
    assert(!drain.Drained(30000));
    assert(drain.DeadlineMs(15, 5) == 140000 && drain.DeadlineMs(-1, 0) == 120000);
    assert(!SendRoomLifecycleEvent(argv[1], "start"));
    assert(SendRoomLifecycleEvent(argv[1], "end"));
    assert(!SendRoomLifecycleEvent(argv[1], "end"));
    HostToken.clear();
    assert(!SendRoomLifecycleEvent(argv[1], "end"));
    std::cout << "postmatch lifecycle checks passed\n";
}
