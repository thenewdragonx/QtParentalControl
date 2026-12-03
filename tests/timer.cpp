#include "../timer.hpp"
#include <cstdlib>
void check(bool v){if(!v)std::abort();}
int main(){using namespace std::chrono_literals; Timer t; auto n=Timer::Clock::time_point{};check(t.state==Timer::Idle);t.start(n,7200s);check(t.remaining(n)==7200);t.tick(n+7199s);check(t.state==Timer::Running);t.tick(n+7200s);check(t.state==Timer::Locked);check(t.remaining(n+7200s)==60);t.lock(n+7230s);check(t.remaining(n+7230s)==30);t.tick(n+7260s);check(t.state==Timer::Expired);t.start(n+7261s,120s);check(t.state==Timer::Running);t.lock(n+7262s);check(t.state==Timer::Locked);t.start(n+7263s,120s);check(t.remaining(n+7263s)==120);}
