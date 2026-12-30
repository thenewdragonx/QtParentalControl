#include "../serial_worker.hpp"
#include <QCoreApplication>
#include <QEventLoop>
#include <QTimer>
#include <atomic>
#include <cstdlib>
#include <iostream>
struct State {
    QThread* owner=QThread::currentThread();
    int value=0;
};
void check(bool ok,const char* msg){if(!ok){std::cerr<<msg<<'\n';std::exit(1);}}
int main(int argc,char** argv){
    QCoreApplication app(argc,argv);
    qpc::SerialWorker<State> worker;
    auto* gui=QThread::currentThread();
    int callbacks=0,ticks=0;
    QTimer tick;
    QObject::connect(&tick,&QTimer::timeout,&app,[&]{++ticks;});
    tick.start(10);
    QEventLoop loop;
    for(int i=0;i<8;++i)
        check(worker.submit([gui](State& s){
            check(QThread::currentThread()==s.owner&&s.owner!=gui,"worker affinity");
            if(s.value==0)QThread::msleep(150);
            return ++s.value;
        },[&](int n){
            check(QThread::currentThread()==gui&&n==++callbacks,"FIFO completion on GUI");
            if(callbacks==8)loop.quit();
        }),"submit");
    check(!worker.submit([](State&){return 0;},[](int){}),"bounded");
    QTimer::singleShot(5000,&loop,&QEventLoop::quit);
    loop.exec();
    check(callbacks==8&&ticks>0&&!worker.busy(),"GUI remains responsive");
    std::atomic<int> final=0;
    check(worker.submit([&](State& s){final=++s.value;return s.value;},[](int){check(false,"callback after close");}),"final write");
    worker.close();
    check(final==9,"close drains accepted operations");
    QCoreApplication::processEvents();
    check(!worker.submit([](State&){return 0;},[](int){}),"closed");
    std::cout<<"async_worker: passed\n";
}
