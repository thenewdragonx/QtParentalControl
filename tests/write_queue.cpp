#include "../write_queue.hpp"
#include <cstdlib>
#include <iostream>
using qpc::WriteState;
void check(bool ok,const char* msg){if(!ok){std::cerr<<msg<<'\n';std::exit(1);}}
int main(){
    qpc::LatestWrite<int> q;
    check(q.state()==WriteState::Committed&&!q.take(),"empty");
    auto first=q.offer(1);
    auto job=q.take();check(job&&job->revision==first&&job->value==1,"first");
    for(int i=2;i<=100000;++i)q.offer(i);
    check(q.active()&&q.waiting()&&!q.take(),"bounded coalescing");
    check(!q.complete(first+1,true),"wrong completion rejected");
    check(q.complete(first,false)&&q.state()==WriteState::Pending,"obsolete failure cannot mark latest failed");
    job=q.take();check(job&&job->value==100000,"latest retained");
    check(!q.complete(first,true),"stale completion rejected");
    check(q.complete(job->revision,true)&&q.state()==WriteState::Committed,"latest commit");
    q.offer(42);job=q.take();check(job&&q.complete(job->revision,false)&&q.state()==WriteState::Failed,"failed latest");
    q.offer(43);job=q.take();check(job&&q.complete(job->revision,true)&&q.state()==WriteState::Committed,"retry");
    std::cout<<"write_queue: all scenarios passed\n";
}
