#pragma once
#include <cstdint>
#include <optional>
#include <utility>
namespace qpc {
enum class WriteState { Committed, Pending, Failed };
// Optional signed discovery marker, shared by every server adapter.
inline constexpr const char* storageMarker(WriteState state){
    switch(state){
    case WriteState::Committed:return "storage-ok";
    case WriteState::Pending:return "storage-pending";
    case WriteState::Failed:return "storage-error";
    }
    return "";
}
// One in-flight operation and at most one newest pending value.
// Only the owner thread may access this queue.
template<class T>
class LatestWrite {
public:
    struct Job {std::uint64_t revision;T value;};
private:
    std::uint64_t latest_=0;
    std::optional<Job> waiting_,active_;
    WriteState state_=WriteState::Committed;
public:
    std::uint64_t offer(T value){
        waiting_=Job{++latest_,std::move(value)};
        state_=WriteState::Pending;return latest_;
    }
    std::optional<Job> take(){
        if(active_||!waiting_)return {};
        active_=std::move(waiting_);waiting_.reset();return active_;
    }
    bool complete(std::uint64_t revision,bool ok){
        if(!active_||active_->revision!=revision)return false;
        active_.reset();
        if(revision==latest_)state_=ok?WriteState::Committed:WriteState::Failed;
        else state_=WriteState::Pending;
        return true;
    }
    WriteState state()const{return state_;}
    bool active()const{return active_.has_value();}
    bool waiting()const{return waiting_.has_value();}
};
}
