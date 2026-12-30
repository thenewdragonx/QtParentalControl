#include "../session.hpp"
#include <cstdlib>
void check(bool v){if(!v)std::abort();}
int main(){SessionController s;int l=0,p=0;auto lock=[&]{++l;};auto power=[&]{++p;};auto run=[&](Timer::State t,bool e){s.update(t,e,lock,power);};run(Timer::Running,true);check(l==0);for(int i=0;i<1000;++i)run(Timer::Locked,true);check(l==1&&p==0);run(Timer::Expired,true);run(Timer::Expired,true);check(l==1&&p==1);run(Timer::Running,true);run(Timer::Expired,false);run(Timer::Expired,true);check(l==2&&p==1);
struct Fake final:qpc::ActionPort{int l=0,p=0;void requestLock() override{++l;}void requestPoweroff() override{++p;}} fake;
SessionController common;common.update(Timer::Locked,true,fake);common.update(Timer::Expired,true,fake);
common.update(Timer::Expired,true,fake);check(fake.l==1&&fake.p==1);
}
