#pragma once
#include <optional>
namespace qpc {
enum class VaultCommit { StageFailed, PublishFailed, Committed, CleanupPending };
// Never retire either slot after an uncertain settings write. The durable
// reference could point to either slot. A cleanup failure is not a rollback.
template<class Handle,class Stage,class Publish,class Retire>
VaultCommit replaceSecret(const Handle& prior,Stage stage,Publish publish,Retire retire){
    const std::optional<Handle> next=stage();
    if(!next||*next==Handle{})return VaultCommit::StageFailed;
    if(!publish(*next))return VaultCommit::PublishFailed;
    if(prior!=Handle{}&&prior!=*next&&!retire(prior))return VaultCommit::CleanupPending;
    return VaultCommit::Committed;
}
}
