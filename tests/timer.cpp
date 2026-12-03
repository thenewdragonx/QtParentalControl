#include "../timer.hpp"
#include <cstdlib>
void check(bool v){if(!v)std::abort();}
int main(){using namespace std::chrono_literals; auto n=Timer::Clock::time_point{};
// Проверяем все допустимые лимиты, границы и отмену выключения.
for(int i=1;i<=86400;++i){Timer t;auto d=Timer::Seconds(i);check(t.state==Timer::Idle);t.start(n,d);check(t.remaining(n)==i);t.tick(n+d-1ms);check(t.state==Timer::Running);t.tick(n+d);check(t.state==Timer::Locked);check(t.remaining(n+d)==60);t.lock(n+d+30s);check(t.remaining(n+d+30s)==30);t.tick(n+d+59s);check(t.state==Timer::Locked);t.tick(n+d+60s);check(t.state==Timer::Expired);t.start(n+d+61s,120s);check(t.state==Timer::Running);t.lock(n+d+62s);t.start(n+d+63s,120s);check(t.remaining(n+d+63s)==120);}
}
