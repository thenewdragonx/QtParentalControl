#include "../managed_policy.hpp"
#include <cstdlib>
#include <iostream>
using namespace qpc;
#define CHECK(x) do{if(!(x)){std::cerr<<"FAIL: "<<#x<<'\n';std::abort();}}while(false)
struct Mock final:ManagedPort {
    bool applied=false,accept=true,healthy=true,releaseOk=true;
    int requests=0,checks=0,ends=0;
    bool apply(bool restricted)override{
        ++requests;
        if(!accept)return false;
        applied=restricted;return true;
    }
    bool check(bool restricted)override{++checks;return healthy&&restricted==applied;}
    bool end()override{++ends;if(releaseOk)applied=false;return releaseOk;}
};
int main(){
    {ManagedPolicy m;Mock p;
        CHECK(!m.reconcile(Timer::Locked,true,p));m.begin(0);
        CHECK(m.reconcile(Timer::Expired,true,p)&&m.verify(p)&&p.requests==0&&p.checks==0);
        CHECK(m.stop(p)&&m.stop(p)&&p.ends==1);
    }
    {ManagedPolicy m;Mock p;m.begin(1);
        for(int i=0;i<20;++i)CHECK(m.reconcile(Timer::Expired,false,p));
        CHECK(m.state()==ManagedState::Waiting&&p.requests==0&&m.verify(p));
        CHECK(m.reconcile(Timer::Running,true,p)&&m.state()==ManagedState::Ready&&p.requests==0);
        CHECK(m.reconcile(Timer::Locked,false,p)&&p.applied&&m.state()==ManagedState::Applied);
        CHECK(m.reconcile(Timer::Expired,false,p)&&p.requests==1);
        CHECK(m.reconcile(Timer::Running,true,p)&&!p.applied&&p.requests==2);
        CHECK(m.reconcile(Timer::Locked,true,p)&&p.requests==3);
        CHECK(m.stop(p)&&!p.applied&&p.ends==1);
        CHECK(!m.reconcile(Timer::Locked,true,p));m.begin(1);CHECK(!m.begun());
    }
    {ManagedPolicy m;Mock p;m.begin(1);
        CHECK(m.reconcile(Timer::Expired,true,p)&&p.applied);
        p.accept=false;CHECK(!m.reconcile(Timer::Running,true,p)&&m.state()==ManagedState::Fault);
        CHECK(!m.reconcile(Timer::Locked,true,p)&&p.requests==2);
        p.accept=true;CHECK(!m.reconcile(Timer::Running,true,p)&&!p.applied&&p.requests==3);
        CHECK(m.state()==ManagedState::Fault&&m.stop(p));
    }
    {ManagedPolicy m;Mock p;m.begin(1);p.accept=false;
        CHECK(!m.reconcile(Timer::Locked,true,p)&&m.state()==ManagedState::Fault);
        CHECK(!m.reconcile(Timer::Expired,false,p)&&p.requests==1);
        CHECK(!m.verify(p)&&p.checks==0);
    }
    {ManagedPolicy m;Mock p;m.begin(1);p.healthy=false;
        CHECK(!m.verify(p)&&m.state()==ManagedState::Fault);
        CHECK(!m.reconcile(Timer::Locked,true,p)&&p.requests==0);
        p.releaseOk=false;CHECK(!m.stop(p)&&!m.stop(p)&&p.ends==1);
    }
    {ManagedPolicy m;Mock p;m.begin(3);CHECK(m.state()==ManagedState::Fault);
        CHECK(!m.reconcile(Timer::Locked,true,p)&&p.requests==0);
        CHECK(!m.reconcile(Timer::Running,true,p)&&p.requests==1);
        CHECK(m.stop(p));
    }
    std::cout<<"managed_policy: role gating, restart, authenticated arm, expiry, fault latch, release PASS\n";
}
