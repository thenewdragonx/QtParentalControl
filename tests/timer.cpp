#include "../timer.hpp"
#include <cstdlib>
void check(bool v){if(!v)std::abort();}
int main(){using namespace std::chrono_literals; auto n=Timer::Clock::time_point{};
// Проверяем все допустимые лимиты, границы и отмену выключения.
for(int i=1;i<=86400;++i){Timer t;auto d=Timer::Seconds(i);check(t.state==Timer::Idle);t.start(n,d);check(t.remaining(n)==i);t.tick(n+d-1ms);check(t.state==Timer::Running);t.tick(n+d);check(t.state==Timer::Locked);check(t.remaining(n+d)==60);t.lock(n+d+30s);check(t.remaining(n+d+30s)==30);t.tick(n+d+59s);check(t.state==Timer::Locked);t.tick(n+d+60s);check(t.state==Timer::Expired);t.start(n+d+61s,120s);check(t.state==Timer::Running);t.lock(n+d+62s);t.start(n+d+63s,120s);check(t.remaining(n+d+63s)==120);}
// Проверка некорректных лимитов и задержки обработки таймера.
Timer t;t.start(n,0s);check(t.remaining(n)==1);t.start(n,90000s);check(t.remaining(n)==86400);t.start(n,1s);t.tick(n+100s);check(t.state==Timer::Locked);check(t.remaining(n+100s)==60);t.tick(n+160s);check(t.state==Timer::Expired);t.lock(n+170s);check(t.state==Timer::Expired);t.start(n+180s,2s);check(t.remaining(n+180s)==2);
// Восстановление снимка после перезапуска, включая повреждённые данные.
for(int i=1;i<=86400;++i){Timer r;check(r.restore(n,Timer::Running,i,86400));check(r.remaining(n)==i);r.tick(n+Timer::Seconds(i));check(r.state==Timer::Locked);}
Timer r;check(r.restore(n,Timer::Locked,17,7200));r.tick(n+17s);check(r.state==Timer::Expired);check(!r.restore(n,99,0,7200));check(!r.restore(n,Timer::Locked,61,7200));check(!r.restore(n,Timer::Running,100,99));check(!r.restore(n,Timer::Idle,1,7200));check(!r.restore(n,Timer::Running,-1,7200));check(r.restore(n,Timer::Expired,0,7200));
}
