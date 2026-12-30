#pragma once
#include <QObject>
#include <QThread>
#include <QMetaObject>
#include <memory>
#include <utility>

namespace qpc {
// All State construction, operation and destruction occur on the worker thread.
// Completions are delivered to this QObject's owner thread. Bounded submissions;
// close waits for accepted work without delivering callbacks during destruction.
template<class State>
class SerialWorker final:public QObject {
    struct Endpoint final:QObject {std::unique_ptr<State> state;};
    QThread worker_;
    Endpoint* endpoint_=nullptr;
    int pending_=0;
    bool closing_=false;
    static constexpr int limit_=8;
public:
    SerialWorker(){
        endpoint_=new Endpoint;
        endpoint_->moveToThread(&worker_);
        QObject::connect(&worker_,&QThread::finished,endpoint_,&QObject::deleteLater);
        worker_.start();
    }
    ~SerialWorker()override{close();}
    SerialWorker(const SerialWorker&)=delete;
    SerialWorker& operator=(const SerialWorker&)=delete;
    bool busy()const{return pending_!=0;}
    template<class Work,class Done>
    bool submit(Work work,Done done){
        Q_ASSERT(QThread::currentThread()==thread());
        if(closing_||pending_>=limit_)return false;
        ++pending_;
        const bool queued=QMetaObject::invokeMethod(endpoint_,[this,ep=endpoint_,work=std::move(work),done=std::move(done)]()mutable{
            if(!ep->state)ep->state=std::make_unique<State>();
            auto result=work(*ep->state);
            QMetaObject::invokeMethod(this,[this,done=std::move(done),result=std::move(result)]()mutable{
                --pending_;
                if(!closing_)done(std::move(result));
            },Qt::QueuedConnection);
        },Qt::QueuedConnection);
        if(!queued)--pending_;
        return queued;
    }
    void close(){
        Q_ASSERT(QThread::currentThread()==thread());
        if(closing_)return;
        closing_=true;
        // FIFO barrier: even if the GUI loop has stopped, accepted writes finish.
        QMetaObject::invokeMethod(endpoint_,[ep=endpoint_]{ep->state.reset();},Qt::BlockingQueuedConnection);
        worker_.quit();worker_.wait();endpoint_=nullptr;
    }
};
}
