#include "../vault_transaction.hpp"
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>
void check(bool v){if(!v)std::abort();}
int main(){
    using qpc::VaultCommit;
    for(unsigned mask=0;mask<8;++mask){
        std::vector<std::string> events;
        const bool staged=mask&1,published=mask&2,retired=mask&4;
        const auto status=qpc::replaceSecret<std::string>("old",
            [&]()->std::optional<std::string>{events.push_back("stage");if(!staged)return {};return "new";},
            [&](const auto& h){check(h=="new");events.push_back("publish");return published;},
            [&](const auto& h){check(h=="old");events.push_back("retire");return retired;});
        if(!staged){check(status==VaultCommit::StageFailed&&events==std::vector<std::string>{"stage"});}
        else if(!published){check(status==VaultCommit::PublishFailed&&events==std::vector<std::string>{"stage","publish"});}
        else{check(status==(retired?VaultCommit::Committed:VaultCommit::CleanupPending)&&events==std::vector<std::string>{"stage","publish","retire"});}
    }
    // Unchanged handle and first save never retire any record.
    for(auto old:{std::string{},std::string("same")}){
        auto r=qpc::replaceSecret<std::string>(old,[]()->std::optional<std::string>{return "same";},
            [](const auto&){return true;},[](const auto&){std::abort();return false;});
        check(r==VaultCommit::Committed);
    }
    auto invalid=qpc::replaceSecret<std::string>("old",[]()->std::optional<std::string>{return "";},
        [](const auto&){std::abort();return false;},[](const auto&){std::abort();return false;});
    check(invalid==VaultCommit::StageFailed);
    std::cout<<"8 failure combinations, unchanged/first handle and invalid handle: PASS\n";
}
